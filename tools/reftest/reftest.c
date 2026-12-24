/*
 * Calls the callbacks the core uses, many times on one thread that doesn't
 * return to Java in between, as carrier_run() does. See RefTest.java.
 */
#include <jni.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "carrierHandler.h"

#define EXPORT __attribute__((visibility("default")))

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
    return t.tv_sec * 1e6 + t.tv_nsec / 1e3;
}

/* One round: a live message, a stored one, and the rarer events. */
static void round_(HandlerContext* hc, int all)
{
    static const char id[] = "TestTestTestTestTestTestTestTestTestTestTest";
    static const char msg[1381];
    Carrier* c = hc->nativeCarrier;
    CarrierCallbacks* cb = &carrierCallbacks;
    CarrierFriendInfo fi;

    cb->friend_message(c, id, msg, sizeof(msg), 1766570000000000LL, false, hc);
    if (!all)
        return;

    memset(&fi, 0, sizeof(fi));
    strcpy(fi.user_info.userid, id);
    cb->idle(c, hc);
    cb->connection_status(c, CarrierConnectionStatus_Connected, hc);
    cb->ready(c, hc);
    cb->self_info(c, &fi.user_info, hc);
    cb->friend_list(c, &fi, hc);
    cb->friend_list(c, NULL, hc);
    cb->friend_connection(c, id, CarrierConnectionStatus_Connected, hc);
    cb->friend_info(c, id, &fi, hc);
    cb->friend_presence(c, id, CarrierPresenceStatus_Away, hc);
    cb->friend_request(c, id, &fi.user_info, "hello", hc);
    cb->friend_added(c, &fi, hc);
    cb->friend_removed(c, id, hc);
    cb->friend_offline_message(c, id, msg, sizeof(msg), 1766570000000000LL, hc);
    cb->friend_invite(c, id, NULL, "hello", 6, hc);
    cb->group_invite(c, id, "cookie", 6, hc);
    cb->group_callbacks.group_connected(c, id, hc);
    cb->group_callbacks.group_message(c, id, id, "hello", 6, hc);
    cb->group_callbacks.group_title(c, id, id, "title", hc);
    cb->group_callbacks.peer_name(c, id, id, "name", hc);
    cb->group_callbacks.peer_list_changed(c, id, hc);
}

/* CPU microseconds per call of the last tenth; the references are counted in Java. */
JNIEXPORT EXPORT jdouble JNICALL Java_RefTest_run(JNIEnv* env, jclass clazz, jobject carrier,
                                                  jobject callbacks, jint rounds, jboolean all)
{
    HandlerContext* hc = calloc(1, sizeof(*hc));
    double t = 0;

    handlerCtxtSet(hc, env, carrier, callbacks);
    hc->env = env;
    hc->nativeCarrier = (Carrier*)hc;
    for (int i = 0; i < rounds; i++) {
        if (i == rounds - rounds / 10)
            t = now();
        round_(hc, all);
    }
    t = (now() - t) / (rounds / 10);
    handlerCtxtCleanup(hc, env);

    /* Still inside native code: let Java write the table of this thread to the log. */
    (*env)->CallStaticVoidMethod(env, clazz, (*env)->GetStaticMethodID(env, clazz, "dump", "()V"));
    return t;
}
