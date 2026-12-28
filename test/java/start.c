/* start.c: runs the class T in the jar given, with the image's Java and nothing of the layer. */
#include <jni.h>
#include <pthread.h>
#include <stdio.h>

static void *java(void *jar)
{
	char path[256];
	JavaVMOption options[] = { { path }, { "-Xusejit:false" }, { "-Xnoimage-dex2oat" } };
	JavaVMInitArgs args = { JNI_VERSION_1_6, sizeof(options) / sizeof(*options), options, JNI_FALSE };
	JavaVM *vm;
	JNIEnv *env;
	jclass test;

	snprintf(path, sizeof(path), "-Djava.class.path=%s", (char *)jar);
	if (JNI_CreateJavaVM(&vm, &env, &args) || !(test = (*env)->FindClass(env, "T")))
		return NULL;
	(*env)->CallStaticVoidMethod(env, test, (*env)->GetStaticMethodID(env, test, "main", "([Ljava/lang/String;)V"), NULL);
	return NULL;
}

int main(int argc, char **argv)
{
	pthread_attr_t attributes;
	pthread_t thread;

	/* In a thread: the runtime protects the end of its stack, and QEMU's first one ends elsewhere than it says. */
	pthread_attr_init(&attributes);
	pthread_attr_setstacksize(&attributes, 8 << 20);
	if (!pthread_create(&thread, &attributes, java, argv[1]))
		pthread_join(thread, NULL);
	return 2;   /* T ends the program itself */
}
