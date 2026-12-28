// for dladdr
#define _GNU_SOURCE

#include <gtk/gtk.h>

#include "../api-impl-jni/defines.h"
#include "../api-impl-jni/util.h"
#include "../api-impl-jni/app/android_app_Activity.h"
#include "../api-impl-jni/content/android_content_Context.h"
#include "../api-impl-jni/graphics/AndroidPaint.h"
#include "../api-impl-jni/graphics/painting.h"

#include "libc_bio_path_overrides.h"

#include <dlfcn.h>
#include <errno.h>
#include <libgen.h>
#include <locale.h>
#include <stdio.h>
#include <sys/resource.h>
#include <sys/stat.h>

#ifndef DEFFILEMODE
	#define DEFFILEMODE (S_IRUSR | S_IWUSR | S_IRGRP | S_IWGRP | S_IROTH | S_IWOTH) /* 0666*/
#endif

GtkWidget *window;

// standard Gtk Application stuff, more or less

gboolean app_exit(GtkWindow *self, JNIEnv *env) // TODO: do more cleanup?
{
	activity_close_all();
	return false;
}

// this is the equivalent of /data/data/com.example.app/
char *app_data_dir = NULL;
char *get_app_data_dir()
{
	return app_data_dir;
}

char *construct_classpath(char *prefix, char **cp_array, size_t len)
{
	size_t result_len = strlen(prefix);
	for (int i = 0; i < len; i++) {
		if (cp_array[i])
			result_len += strlen(cp_array[i]) + 1; // the 1 is for either : or the final \0
	}

	char *result = malloc(result_len);
	strcpy(result, prefix);
	for (int i = 0; i < len; i++) {
		if (cp_array[i]) {
			if (i > 0)
				strcat(result, ":");
			strcat(result, cp_array[i]);
		}
	}

	return result;
}

/* Java's language is the desktop's: -Duser.locale=pt-BR for LANG=pt_BR.UTF-8. NULL if none is set. */
static char *locale_option(void)
{
	const char *lang = getenv("LANG");
	size_t length = lang ? strcspn(lang, ".@") : 0;

	if (!length || !strncmp(lang, "C", length) || !strncmp(lang, "POSIX", length))
		return NULL;
	return g_strdelimit(g_strdup_printf("-Duser.locale=%.*s", (int)length, lang), "_", '-');
}

JNIEnv *create_vm(char *api_impl_jar, char *apk_classpath, char *framework_res_apk, char *api_impl_natives_dir, char *app_lib_dir, char **extra_jvm_options)
{
	JavaVM *jvm;
	JNIEnv *env;
	JavaVMInitArgs args = {
		.version = JNI_VERSION_1_6,
		.nOptions = 4,
	};
	JavaVMOption *options;

	int option_counter = args.nOptions;

	char *locale = locale_option();

	if (locale)
		args.nOptions += 1;
	if (extra_jvm_options)
		args.nOptions += g_strv_length(extra_jvm_options);
	options = malloc(sizeof(JavaVMOption) * args.nOptions);

	options[0].optionString = construct_classpath("-Djava.library.path=", (char *[]){api_impl_natives_dir, app_lib_dir}, 2);

	// ATLPaths relies on the first element in java.class.path being api-impl.jar
	options[1].optionString = construct_classpath("-Djava.class.path=", (char *[]){api_impl_jar, framework_res_apk}, 2);
	// ATLLoadedApp relies on the first element in atl.app.class.path being the main apk
	options[2].optionString = construct_classpath("-Datl.app.class.path=", (char *[]){apk_classpath}, 1);
	options[3].optionString = construct_classpath("-Datl.app.library.path=", (char *[]){api_impl_natives_dir, app_lib_dir}, 2);
	if (locale)
		options[option_counter++].optionString = locale;

	while (extra_jvm_options && *extra_jvm_options) {
		options[option_counter++].optionString = *(extra_jvm_options++);
	}

	args.options = options;
	args.ignoreUnrecognized = JNI_FALSE;

	int ret = JNI_CreateJavaVM(&jvm, (void **)&env, &args);
	if (ret < 0) {
		fprintf(stderr, "Unable to Launch JVM\n");
	} else {
		fprintf(stderr, "JVM launched successfully\n");
	}

	free(options);
	return env;
}

/*
 * There is no way to get a nice clean callback for when the window is ready to be used for stuff
 * that requires non-zero dimensions, so we just check periodically
 */
gboolean hacky_on_window_focus_changed_callback(JNIEnv *env)
{
	if (gtk_widget_get_width(window) != 0) {
		activity_window_ready();
		return G_SOURCE_REMOVE;
	}

	return G_SOURCE_CONTINUE;
}

// this is exported by the shim bionic linker
void dl_parse_library_path(const char *path, char *delim);

#define REL_DEX_INSTALL_PATH              "../java/dex"

#define REL_API_IMPL_JAR_INSTALL_PATH     "android_translation_layer/api-impl.jar"
#define REL_API_IMPL_NATIVES_INSTALL_PATH "android_translation_layer/natives"
#define REL_FRAMEWORK_RES_INSTALL_PATH    "android_translation_layer/framework-res.apk"

struct jni_callback_data {
	char *apk_main_activity_class;
	uint32_t window_width;
	uint32_t window_height;
	char **extra_jvm_options;
};

char *find_jar_or_die(char *installed_path, char *install_prefix)
{
	char *path = g_strdup_printf("%s/%s", install_prefix, installed_path);

	if (access(path, F_OK) < 0) {
		fprintf(stderr, "error: can't stat %s (%s)\n",
		        path, strerror(errno));
		exit(1);
	}

	return path;
}

static void open(GtkApplication *app, GFile **files, gint nfiles, const gchar *hint, struct jni_callback_data *d)
{
	/* GTK repaints the area of a letter's exact outline. With hinting a letter can be drawn one
	 * pixel taller, and that pixel stayed on the screen when the text changed. */
	g_object_set(gtk_settings_get_default(), "gtk-font-rendering", GTK_FONT_RENDERING_MANUAL, "gtk-xft-hinting", 0, NULL);
	char *dex_install_dir;
	char *api_impl_jar;
	char *framework_res_apk = NULL;
	const char *package_name;
	int ret;
	jobject activity_object;
	jobject application_object;

	char **apk_classpaths = g_new0(gchar *, nfiles + 1); // +1 for NULL terminator for g_strjoinv
	char *apk_name = g_file_get_basename(files[0]);
	for (int i = 0; i < nfiles; i++) {
		apk_classpaths[i] = g_file_get_path(files[i]);
		if (apk_classpaths[i] == NULL) {
			fprintf(stderr, "error: the specified file path (%s) doesn't seem to be valid\n", g_file_get_uri(files[i]));
			exit(1);
		}
		if (access(apk_classpaths[i], F_OK) < 0) {
			fprintf(stderr, "error: the specified file path (%s) doesn't seem to exist (%m)\n", apk_classpaths[i]);
			exit(1);
		}
	}
	char *apk_classpath = g_strjoinv(":", apk_classpaths);
	g_free(apk_classpaths);

	Dl_info libart_so_dl_info;
	// JNI_CreateJavaVM chosen arbitrarily, what matters is that it's a symbol exported by by libart.so
	// TODO: we shouldn't necessarily count on art being installed in the same prefix as we are
	void *_JNI_CreateJavaVM = dlsym(RTLD_NEXT, "JNI_CreateJavaVM");
	dladdr(_JNI_CreateJavaVM, &libart_so_dl_info);
	// make sure we didn't get NULL
	if (libart_so_dl_info.dli_fname) {
		// it's simpler if we can modify the string, so strdup it
		char *libart_so_full_path = strdup(libart_so_dl_info.dli_fname);
		*strrchr(libart_so_full_path, '/') = '\0'; // now we should have something like /usr/lib64/art
		dex_install_dir = g_strdup_printf("%s/%s", libart_so_full_path, REL_DEX_INSTALL_PATH);
		free(libart_so_full_path);
	} else {
		fprintf(stderr, "error: couldn't find art install path\n");
		exit(1);
	}

	char *app_data_dir_base = getenv("ANDROID_APP_DATA_DIR");
	if (!app_data_dir_base) {
		fprintf(stderr, "error: ANDROID_APP_DATA_DIR not set\n");
		exit(1);
	}

	// TODO: we should possibly use the app id instead, but we don't currently have a way to get that soon enough
	// arguably both the app id and the apk name might have an issue with duplicates, but if two apks use the same app id, chances are it's less of an issue than when two apks have the same name
	// !IMPORTANT! Unity can't comprehend that a directory name could end in .apk, so we have to avoid that here by adding `_`
	app_data_dir = g_strdup_printf("%s/%s_/", app_data_dir_base, apk_name);

	ret = mkdir(app_data_dir, DEFFILEMODE | S_IXUSR | S_IXGRP | S_IXOTH);
	if (ret && errno != EEXIST) {
		fprintf(stderr, "can't create app data dir %s (%s)\n", app_data_dir, strerror(errno));
		exit(1);
	}

	api_impl_jar = find_jar_or_die(REL_API_IMPL_JAR_INSTALL_PATH, dex_install_dir);
	framework_res_apk = find_jar_or_die(REL_FRAMEWORK_RES_INSTALL_PATH, dex_install_dir);

	char *api_impl_natives_dir = g_strdup_printf("%s/%s", dex_install_dir, REL_API_IMPL_NATIVES_INSTALL_PATH);

	char *app_lib_dir = malloc(strlen(app_data_dir) + strlen("/lib") + 1); // +1 for NULL
	strcpy(app_lib_dir, app_data_dir);
	strcat(app_lib_dir, "/lib");
	// create lib dir
	mkdir(app_lib_dir, DEFFILEMODE | S_IXUSR | S_IXGRP | S_IXOTH);

	// Apps which extract libraries on their own can place them anywhere in app_data_dir. Therefore, we add app_data_dir/** to the
	// BIONIC_LD_LIBRARY_PATH. While app_data_dir/lib is already matched by the wildcard, it needs to be specified again to allow loading
	// libraries by libname from app_data_dir/lib
	char *ld_path = getenv("BIONIC_LD_LIBRARY_PATH");
	ld_path = (ld_path ? ld_path : "");
	ld_path = g_strdup_printf("%s:%s**:%s", app_lib_dir, app_data_dir, ld_path);
	// calling directly into the shim bionic linker to whitelist the app's lib dir as containing bionic-linked libraries
	dl_parse_library_path(ld_path, ":");
	g_free(ld_path);

	JNIEnv *env = create_vm(api_impl_jar, apk_classpath, framework_res_apk, api_impl_natives_dir, app_lib_dir, d->extra_jvm_options);

	free(app_lib_dir);

	jclass display_class = _CACHED_CLASS(Display);
	_SET_STATIC_INT_FIELD(display_class, "window_width", d->window_width);
	_SET_STATIC_INT_FIELD(display_class, "window_height", d->window_height);

	/* -- register our JNI library under the appropriate classloader -- */

	/* 'android/view/View' is part of the "hax.dex" package, any other class from that package would serve just as well */
	jobject class_loader = J__Class__getClassLoader(env, _CACHED_CLASS(View));

	jobject java_runtime = J__Runtime__getRuntime(env);

	/* this method is private, but it seems we get away with calling it from C */
	J__Runtime__loadLibrary(env, java_runtime, _JSTRING("translation_layer_main"), class_loader);

	(*env)->GetJavaVM(env, &jvm);

	/* -- misc -- */

	painting_init();
	android_paint_init();
	window = gtk_application_window_new(app);
	GtkWidget *stack = gtk_stack_new();
	gtk_stack_set_transition_type(GTK_STACK(stack), GTK_STACK_TRANSITION_TYPE_SLIDE_LEFT_RIGHT);
	gtk_window_set_child(GTK_WINDOW(window), stack);

	gtk_window_set_decorated(GTK_WINDOW(window), FALSE);

	// Load default css stylesheet
	GtkCssProvider *cssProvider = gtk_css_provider_new();
	gtk_css_provider_load_from_resource(cssProvider, "/com/gitlab/android-translation-layer/android-translation-layer/default-stylesheet.css");
	gtk_style_context_add_provider_for_display(gdk_display_get_default(), GTK_STYLE_PROVIDER(cssProvider), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);

	prepare_main_looper(env);

	// construct Application
	application_object = J__Context__createApplication(env, _INTPTR(window));
	if ((*env)->ExceptionCheck(env))
		(*env)->ExceptionDescribe(env);

	J__ContentProvider__createContentProviders(env);
	if ((*env)->ExceptionCheck(env))
		(*env)->ExceptionDescribe(env);

	J__Application__onCreate(env, application_object);
	if ((*env)->ExceptionCheck(env))
		(*env)->ExceptionDescribe(env);

	// construct main Activity
	activity_object = J__Activity__createMainActivity(env, _JSTRING(d->apk_main_activity_class),
	                                                  _INTPTR(window), NULL);
	if ((*env)->ExceptionCheck(env))
		(*env)->ExceptionDescribe(env);

	/* -- set the window title -- */

	jstring package_name_jstr = J__Context__getPackageName(env, application_object);
	package_name = package_name_jstr ? _CSTRING(package_name_jstr) : NULL;
	if ((*env)->ExceptionCheck(env))
		(*env)->ExceptionDescribe(env);

	gtk_window_set_title(GTK_WINDOW(window), package_name);
	gtk_window_set_default_size(GTK_WINDOW(window), d->window_width, d->window_height);
	g_signal_connect(window, "close-request", G_CALLBACK(app_exit), env);

	gtk_window_present(GTK_WINDOW(window));

	update_config_for_window(GTK_WINDOW(window));

	activity_start(env, activity_object);

	g_timeout_add(10, G_SOURCE_FUNC(hacky_on_window_focus_changed_callback), env);

	jobject input_queue_callback = g_object_get_data(G_OBJECT(window), "input_queue_callback");
	if (input_queue_callback) {
		jobject input_queue = g_object_get_data(G_OBJECT(window), "input_queue");

		J__InputQueue__Callback__onInputQueueCreated(env, input_queue_callback, input_queue);
		if ((*env)->ExceptionCheck(env))
			(*env)->ExceptionDescribe(env);
	}
}

static void activate(GtkApplication *app, struct jni_callback_data *d)
{
	fprintf(stderr, "error: usage: ./android-translation-layer [app.apk] [-l path/to/activity]\n"
	                "you can specify --help to see the list of options\n");
	exit(1);
}

void init_cmd_parameters(GApplication *app, struct jni_callback_data *d)
{
	const GOptionEntry cmd_params[] = {
		/* clang-format off */
		/* long_name | short_name | flags | arg                 | arg_data                     | description                                                                                   | arg_desc */
		{ "launch-activity",  'l', 0, G_OPTION_ARG_STRING,       &d->apk_main_activity_class,   "the fully qualifed name of the activity you wish to launch (usually the apk's main activity)", "ACTIVITY_NAME" },
		{ "window-width",     'w', 0, G_OPTION_ARG_INT,          &d->window_width,              "window width to launch with (some apps react poorly to runtime window size adjustments)",      "WIDTH"         },
		{ "window-height",    'h', 0, G_OPTION_ARG_INT,          &d->window_height,             "window height to launch with (some apps react poorly to runtime window size adjustments)",     "HEIGHT"        },
		{ "extra-jvm-option", 'X', 0, G_OPTION_ARG_STRING_ARRAY, &d->extra_jvm_options,         "pass an additional option directly to art (e.g -X \"-verbose:jni\")",                          "\"OPTION\""    },
		{NULL}
		/* clang-format on */
	};

	g_application_add_main_option_entries(G_APPLICATION(app), cmd_params);
}

void init__r_debug();

typedef bool(apply_path_overrides_func_type)(char **);
void libc_bio_set_apply_path_overrides_func(apply_path_overrides_func_type *func);

/*
 * The main thread's stack is initialized to 128KiB by Linux.
 * When the stack grows below the allocated mapping, the kernel
 * automagically maps in more memory (as long as there is no existing
 * mapping in the way).
 * However, ART puts in a guard page of it's own in order to catch stack
 * overflows (and if they happen in Java code, it handles them gracefully).
 * When ART uses pthread_getattr_np to get the main thread's stack size,
 * glibc reports RLIMIT_STACK (minus TLS and stuff), while musl reports
 * the current stack size. Therefore on musl we have to pre-grow the stack
 * to make the kernel actually grow the mapping before ART puts in it's guard
 * page and makes further growth impossible.
 */
static void pregrow_stack()
{
	/* set RLIMIT_STACK to 8 MiB, which should fit both our 6 MiB stack and whatever
	 * the libc stores above the top of stack */
	setrlimit(RLIMIT_STACK, &(struct rlimit){8 * MiB, 8 * MiB});
	/* accessing the first element of this array will grow the stack down 6MiB */
	volatile uint8_t dummy[6 * MiB];
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wuninitialized"
	/* noop, but should generate an access because volatile */
	dummy[0] = dummy[0];
#pragma GCC diagnostic pop
}

int main(int argc, char **argv)
{
	GtkApplication *app;
	int status;

	pregrow_stack();

	/* this has to be done in the main executable, so might as well do it here */
	init__r_debug();

	// locale on android is always either C or C.UTF-8, and some apps might unbeknownst to them depend on that
	// for correct functionality
	setenv("LC_ALL", "C.UTF-8", 1);

	libc_bio_set_apply_path_overrides_func(apply_path_overrides);

	struct jni_callback_data *callback_data = malloc(sizeof(struct jni_callback_data));
	callback_data->apk_main_activity_class = NULL;
	callback_data->window_width = 960;
	callback_data->window_height = 540;
	callback_data->extra_jvm_options = NULL;

	app = gtk_application_new("com.example.demo_application", G_APPLICATION_NON_UNIQUE | G_APPLICATION_HANDLES_OPEN | G_APPLICATION_CAN_OVERRIDE_APP_ID);

	// cmdline related setup
	init_cmd_parameters(G_APPLICATION(app), callback_data);
	g_application_set_option_context_summary(G_APPLICATION(app), "a translation layer for running android applications natively on Linux");

	g_signal_connect(app, "activate", G_CALLBACK(activate), callback_data);
	g_signal_connect(app, "open", G_CALLBACK(open), callback_data);
	status = g_application_run(G_APPLICATION(app), argc, argv);
	g_object_unref(app);

	if (jvm) {
		JNIEnv *env = get_jni_env();
		J__System__exit(env, status);
	}

	return status;
}
