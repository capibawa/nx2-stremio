#include <gio/gio.h>

#include "../defines.h"
#include "../util.h"

#include "../generated_headers/android_net_ConnectivityManager.h"

JNIEXPORT jboolean JNICALL Java_android_net_ConnectivityManager_isActiveNetworkMetered(JNIEnv *env, jobject this)
{
	return g_network_monitor_get_network_metered(g_network_monitor_get_default());
}

JNIEXPORT jboolean JNICALL Java_android_net_ConnectivityManager_nativeGetNetworkAvailable(JNIEnv *env, jobject this)
{
	return g_network_monitor_get_network_available(g_network_monitor_get_default());
}

static void on_network_changed(GNetworkMonitor *self, gboolean network_available, jobject listener)
{
	JNIEnv *env = get_jni_env();
	J__ConnectivityManager__Listener__networkChanged(env, listener, network_available);
	if ((*env)->ExceptionCheck(env))
		(*env)->ExceptionDescribe(env);
}

static void unref_listener(gpointer listener, GClosure *closure)
{
	JNIEnv *env = get_jni_env();
	_UNREF(listener);
}

JNIEXPORT jlong JNICALL Java_android_net_ConnectivityManager_nativeRegister(JNIEnv *env, jobject this, jobject listener)
{
	return g_signal_connect_data(g_network_monitor_get_default(), "network-changed", G_CALLBACK(on_network_changed), _REF(listener), unref_listener, 0);
}

JNIEXPORT void JNICALL Java_android_net_ConnectivityManager_nativeUnregister(JNIEnv *env, jobject this, jlong id)
{
	g_signal_handler_disconnect(g_network_monitor_get_default(), id);
}
