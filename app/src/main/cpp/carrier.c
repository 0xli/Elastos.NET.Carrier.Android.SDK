/*
 * Copyright (c) 2018 Elastos Foundation
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */

#include <jni.h>
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <arpa/inet.h>
#include <carrier.h>
#include "log.h"
#include "utils.h"
#include "utilsExt.h"
#include "carrierUtils.h"
#include "groupUtils.h"
#include "carrierHandler.h"
#include "carrierCookie.h"

static
int put_into_groups(JNIEnv *env, jobject jcarrier, jobject jgroupId, jobject jgroup)
{
    jobject jgroups;
    jclass clazz;
    jobject tmp;
    int rc;

    if (!getObjectField(env, jcarrier, "groups", "Ljava/util/Hashtable;", &jgroups)) {
        logE("Carrier::groups field not found");
        return 0;
    }

    clazz = (*env)->GetObjectClass(env, jgroups);
    if (!clazz) {
        (*env)->DeleteLocalRef(env, jgroups);
        logE("Java class 'Hashtable' not found");
        return 0;
    }

    rc = callObjectMethod(env, clazz, jgroups, "put",
                          "("_J("Object;")_J("Object;)")_J("Object;"),
                          &tmp, jgroupId, jgroup);
    (*env)->DeleteLocalRef(env, jgroups);
    (*env)->DeleteLocalRef(env, clazz);
    if (!rc) {
        logE("call method Hashtable::put error");
        return 0;
    }

    (*env)->DeleteLocalRef(env, tmp);
    return 1;
}

static
bool load_group(const char *groupId, void *context)
{
    JNIEnv *env = ((JNIEnv **)context)[0];
    jobject jcarrier = *(((jobject **)context)[1]);
    jstring jgroupId;
    jobject jgroup;
    int rc;

    if (!groupId)
        return true;

    jgroupId = (*env)->NewStringUTF(env, groupId);
    if (!jgroupId) {
        logE("Can not convert C-string(%s) to JAVA-String", groupId);
        return false;
    }

    rc = newJavaGroup(env, jcarrier, jgroupId, &jgroup);
    if (!rc) {
        (*env)->DeleteLocalRef(env, jgroupId);
        logE("Failed to construct Group instance");
        return false;
    }

    rc = put_into_groups(env, jcarrier, jgroupId, jgroup);

    (*env)->DeleteLocalRef(env, jgroupId);
    (*env)->DeleteLocalRef(env, jgroup);

    return rc ? true : false;
}

static
jboolean carrierInit(JNIEnv* env, jobject thiz, jobject joptions, jobject jcallbacks)
{
    OptionsHelper helper;
    Carrier *carrier;
    HandlerContext *hc;
    int rc;

    memset(&helper, 0, sizeof(helper));

    hc = malloc(sizeof(HandlerContext));
    if (!hc) {
        setErrorCode(CARRIER_GENERAL_ERROR(ERROR_OUT_OF_MEMORY));
        return JNI_FALSE;
    }
    memset(hc, 0, sizeof(*hc));

    if (!getOptionsHelper(env, joptions, &helper)) {
        cleanupOptionsHelper(&helper);
        handlerCtxtCleanup(hc, env);
        setErrorCode(CARRIER_GENERAL_ERROR(ERROR_LANGUAGE_BINDING));
        return JNI_FALSE;
    }

    CarrierOptions opts = {
        .udp_enabled = true,
        .persistent_location = helper.persistent_location,
        .secret_key = helper.secret_key,
        .bootstraps_size = helper.bootstraps_size,
        .bootstraps = (BootstrapNode *)helper.bootstraps,
        .express_nodes_size = helper.express_nodes_size,
        .express_nodes = (ExpressNode *)helper.express_nodes
    };

    if (!handlerCtxtSet(hc, env, thiz, jcallbacks)) {
        setErrorCode(CARRIER_GENERAL_ERROR(ERROR_LANGUAGE_BINDING));
        cleanupOptionsHelper(&helper);
        handlerCtxtCleanup(hc, env);
        return JNI_FALSE;
    }

    carrier = carrier_new(&opts, &carrierCallbacks, hc);
    cleanupOptionsHelper(&helper);
    if (!carrier) {
        handlerCtxtCleanup(hc, env);
        logE("Call carrier_new API error");
        setErrorCode(carrier_get_error());
        return JNI_FALSE;
    }

    void *args[] = {env, &thiz};
    rc = carrier_get_groups(carrier, load_group, args);
    if (rc < 0) {
        carrier_kill(carrier);
        handlerCtxtCleanup(hc, env);
        logE("Load persistent groups error");
        setErrorCode(carrier_get_error());
        return JNI_FALSE;
    }

    hc->nativeCarrier = carrier;
    setLongField(env, thiz, "nativeCookie", (uint64_t)hc);

    return JNI_TRUE;
}

static
jboolean carrierRun(JNIEnv* env, jobject thiz, jint jinterval)
{
    HandlerContext *hc = getContext(env, thiz);
    int rc;

    assert(jinterval >= 0);
    assert(hc->nativeCarrier);

    hc->env = env;

    rc = carrier_run(hc->nativeCarrier, jinterval);
    if (rc < 0) {
        logE("Call carrier_run API error");
        setErrorCode(carrier_get_error());
        return JNI_FALSE;
    }
    logI("Native carrier node exited");

    handlerCtxtCleanup(hc, env);

    return JNI_TRUE;
}

static
void carrierKill(JNIEnv* env, jobject thiz)
{
    HandlerContext* hc = getContext(env, thiz);
    assert(hc->nativeCarrier);

    carrier_kill(hc->nativeCarrier);

    setLongField(env, thiz, "nativeCookie", 0);
}

static
jstring getAddress(JNIEnv* env, jobject thiz)
{
    char addrBuf[CARRIER_MAX_ADDRESS_LEN + 1];
    char *address = NULL;
    jstring jaddress;

    address = carrier_get_address(getCarrier(env, thiz), addrBuf, sizeof(addrBuf));
    if (!address) {
        logE("Call carrier_get_address API error");
        setErrorCode(carrier_get_error());
        return NULL;
    }

    jaddress = (*env)->NewStringUTF(env, address);
    if (!jaddress) {
        logE("Can not convert C-string(%s) to JAVA-String", address);
        setErrorCode(CARRIER_GENERAL_ERROR(ERROR_LANGUAGE_BINDING));
        return NULL;
    }
    return jaddress;
}

static
jstring getNodeId(JNIEnv* env, jobject thiz)
{
    char nodeIdBuf[CARRIER_MAX_ID_LEN + 1];
    char* nodeId = NULL;
    jstring jnodeId;

    nodeId = carrier_get_nodeid(getCarrier(env, thiz), nodeIdBuf, sizeof(nodeIdBuf));
    if (!nodeId) {
        logE("Call carrier_get_nodeid API error");
        setErrorCode(carrier_get_error());
        return NULL;
    }

    jnodeId = (*env)->NewStringUTF(env, nodeId);
    if (!jnodeId) {
        logE("Can not convert C-string(%s) to JAVA-String", nodeId);
        setErrorCode(CARRIER_GENERAL_ERROR(ERROR_LANGUAGE_BINDING));
        return NULL;
    }
    return jnodeId;
}

static
jboolean setNospam(JNIEnv *env, jobject thiz, jbyteArray jnospam)
{
    int rc;
    uint32_t nospam = 0;
    jbyte *value;
    jsize jsize;

    value = (*env)->GetByteArrayElements(env, jnospam, NULL);
    jsize = (*env)->GetArrayLength(env, jnospam);
    assert(value);
    assert(jsize == 4);

    //TODO: need to think over again.
    nospam = ntohl(*(uint32_t *)value);

    rc = carrier_set_self_nospam(getCarrier(env, thiz), (uint32_t)nospam);
    if (rc < 0) {
        logE("Call carrier_set_self_nospam API error");
        setErrorCode(carrier_get_error());
        return JNI_FALSE;
    }

    return JNI_TRUE;
}

static
jbyteArray getNospam(JNIEnv *env, jobject thiz)
{
    int rc;
    uint32_t nospam;
    jbyteArray value;

    rc = carrier_get_self_nospam(getCarrier(env, thiz), &nospam);
    if (rc < 0) {
        logE("Call carrier_get_self_nospam API error");
        setErrorCode(carrier_get_error());
        return NULL;
    }

    //TODO: as setNospam.
    nospam = htonl(nospam);

    value = (*env)->NewByteArray(env, sizeof(nospam));
    if (value == NULL) {
        logE("New java byteArray error");
        setErrorCode(CARRIER_GENERAL_ERROR(ERROR_LANGUAGE_BINDING));
        return NULL;
    }

    (*env)->SetByteArrayRegion(env, value, 0, sizeof(nospam), (jbyte *)&nospam);
    return value;
}

static
void secureZero(void *memory, size_t size)
{
    volatile uint8_t *bytes = (volatile uint8_t *)memory;
    while (size--)
        *bytes++ = 0;
}

static
jbyteArray createIdentityAuthProof(JNIEnv *env, jobject thiz,
                                   jbyteArray jserverPublicKey,
                                   jbyteArray jtranscript)
{
    uint8_t serverPublicKey[32];
    uint8_t proof[CARRIER_IDENTITY_AUTH_PROOF_BYTES];
    jbyte *transcript = NULL;
    jbyteArray result = NULL;
    jsize transcriptLen;
    int rc;

    if (!jserverPublicKey || !jtranscript ||
            (*env)->GetArrayLength(env, jserverPublicKey) != 32) {
        setErrorCode(CARRIER_GENERAL_ERROR(ERROR_INVALID_ARGS));
        return NULL;
    }

    transcriptLen = (*env)->GetArrayLength(env, jtranscript);
    if (transcriptLen <= 0 || transcriptLen > 65536) {
        setErrorCode(CARRIER_GENERAL_ERROR(ERROR_INVALID_ARGS));
        return NULL;
    }

    transcript = malloc((size_t)transcriptLen);
    if (!transcript) {
        setErrorCode(CARRIER_GENERAL_ERROR(ERROR_OUT_OF_MEMORY));
        return NULL;
    }

    (*env)->GetByteArrayRegion(env, jserverPublicKey, 0, 32,
                               (jbyte *)serverPublicKey);
    (*env)->GetByteArrayRegion(env, jtranscript, 0, transcriptLen, transcript);
    if ((*env)->ExceptionCheck(env))
        goto cleanup;

    rc = carrier_identity_create_auth_proof(getCarrier(env, thiz),
            serverPublicKey, (const uint8_t *)transcript, (size_t)transcriptLen, proof);
    if (rc < 0) {
        setErrorCode(carrier_get_error());
        goto cleanup;
    }

    result = (*env)->NewByteArray(env, CARRIER_IDENTITY_AUTH_PROOF_BYTES);
    if (!result) {
        setErrorCode(CARRIER_GENERAL_ERROR(ERROR_LANGUAGE_BINDING));
        goto cleanup;
    }
    (*env)->SetByteArrayRegion(env, result, 0, CARRIER_IDENTITY_AUTH_PROOF_BYTES,
                               (const jbyte *)proof);

cleanup:
    secureZero(serverPublicKey, sizeof(serverPublicKey));
    secureZero(proof, sizeof(proof));
    if (transcript) {
        secureZero(transcript, (size_t)transcriptLen);
        free(transcript);
    }
    return result;
}

static
jboolean setSelfInfo(JNIEnv* env, jobject thiz, jobject juserInfo)
{
    CarrierUserInfo ui;
    int rc;

    assert(juserInfo);

    if (!getNativeUserInfo(env, juserInfo, &ui)) {
        logE("Construct C-structured USerInfo object error");
        setErrorCode(CARRIER_GENERAL_ERROR(ERROR_LANGUAGE_BINDING));
        return JNI_FALSE;
    }

    rc = carrier_set_self_info(getCarrier(env, thiz), &ui);
    if (rc < 0) {
        logE("Call carrier_set_self_info API error");
        setErrorCode(carrier_get_error());
        return JNI_FALSE;
    }
    return JNI_TRUE;
}

static
jobject getSelfInfo(JNIEnv* env, jobject thiz)
{
    CarrierUserInfo ui;
    jobject juserInfo;
    int rc;

    rc = carrier_get_self_info(getCarrier(env, thiz), &ui);
    if (rc < 0) {
        logE("Call carrier_get_self_info API error");
        setErrorCode(carrier_get_error());
        return NULL;
    }

    if (!newJavaUserInfo(env, &ui, &juserInfo)) {
        logE("Construct java UserInfo object error");
        setErrorCode(CARRIER_GENERAL_ERROR(ERROR_LANGUAGE_BINDING));
        return NULL;
    }
    return juserInfo;
}

static
jboolean setPresence(JNIEnv *env, jobject thiz, jobject jpresence)
{
    CarrierPresenceStatus presence;
    int rc;

    if (!newNativePresenceStatus(env, jpresence, &presence)) {
        logE("Construct native PresenceStatus error");
        setErrorCode(CARRIER_GENERAL_ERROR(ERROR_LANGUAGE_BINDING));
        return JNI_FALSE;
    }

    rc = carrier_set_self_presence(getCarrier(env, thiz), presence);
    if (rc < 0) {
        logE("Call carrier_set_self_presence API error");
        setErrorCode(carrier_get_error());
        return JNI_FALSE;
    }

    return JNI_TRUE;
}

static
jobject getPresence(JNIEnv *env, jobject thiz)
{
    CarrierPresenceStatus presence;
    jobject jpresence;
    int rc;

    rc = carrier_get_self_presence(getCarrier(env, thiz), &presence);
    if (rc < 0) {
        logE("Call carrier_get_self_presence API error");
        setErrorCode(carrier_get_error());
        return NULL;
    }

    if (!newJavaPresenceStatus(env, presence, &jpresence)) {
        logE("Construct java PresenceStatus error");
        setErrorCode(CARRIER_GENERAL_ERROR(ERROR_LANGUAGE_BINDING));
        return NULL;
    }

    return jpresence;
}

static
jboolean isReady(JNIEnv *env, jobject thiz)
{
    return (jboolean) carrier_is_ready(getCarrier(env, thiz));
}

static
bool friendIteratedCallback(const CarrierFriendInfo* friendInfo, void* context)
{
    jobject jfriendInfo = NULL;

    ARG(context, 0, JNIEnv*, env);
    ARG(context, 1, jobject, jiterator);
    ARG(context, 2, jobject, jcontext);

    if (friendInfo) {
        if (!newJavaFriendInfo(env, friendInfo, &jfriendInfo)) {
            logE("Construct Java FriendInfo object error");
            return false;
        }
    }

    jboolean result = JNI_FALSE;
    if (!callBooleanMethod(env, NULL, jiterator, "onIterated",
                       "("_W("FriendInfo;")_J("Object;)Z"),
                       &result, jfriendInfo, jcontext)) {
        logE("Call method boolean onIterated(FriendInfo, Object error");
    }

    if (jfriendInfo)
        (*env)->DeleteLocalRef(env, jfriendInfo);

    return result;
}

static
jboolean getFriends(JNIEnv* env, jobject thiz, jobject friendIterator, jobject context)
{
    void* argv[] = {
        env,
        friendIterator,
        context
    };
    int rc;

    assert(friendIterator);

    rc = carrier_get_friends(getCarrier(env, thiz), friendIteratedCallback, (void*)argv);
    if (rc < 0) {
        logE("Call carrier_get_friends API error");
        setErrorCode(carrier_get_error());
        return JNI_FALSE;
    }
    return JNI_TRUE;
}

static
jobject getFriend(JNIEnv* env, jobject thiz, jstring jfriendId)
{
    const char *friendId;
    CarrierFriendInfo fi;
    jobject jfriendInfo = NULL;
    int rc;

    assert(jfriendId);

    friendId = (*env)->GetStringUTFChars(env, jfriendId, NULL);
    if (!friendId) {
        setErrorCode(CARRIER_GENERAL_ERROR(ERROR_OUT_OF_MEMORY));
        return NULL;
    }

    rc = carrier_get_friend_info(getCarrier(env, thiz), friendId, &fi);
    (*env)->ReleaseStringUTFChars(env, jfriendId, friendId);

    if (rc < 0) {
        logE("Call carrier_get_friend_info API error");
        setErrorCode(carrier_get_error());
        return NULL;
    }

    if (!newJavaFriendInfo(env, &fi, &jfriendInfo)) {
        logE("Construct java FriendInfo object error");
        setErrorCode(CARRIER_GENERAL_ERROR(ERROR_LANGUAGE_BINDING));
        return NULL;
    }
    return jfriendInfo;
}

static
jboolean labelFriend(JNIEnv* env, jobject thiz, jstring jfriendId, jstring jlabel)
{
    const char *friendId;
    const char *label;
    int rc;

    assert(jfriendId);
    assert(jlabel);

    friendId = (*env)->GetStringUTFChars(env, jfriendId, NULL);
    if (!friendId) {
        setErrorCode(CARRIER_GENERAL_ERROR(ERROR_OUT_OF_MEMORY));
        return JNI_FALSE;
    }
    label = (*env)->GetStringUTFChars(env, jlabel, NULL);
    if (!label) {
        (*env)->ReleaseStringUTFChars(env, jfriendId, friendId);
        setErrorCode(CARRIER_GENERAL_ERROR(ERROR_OUT_OF_MEMORY));
        return JNI_FALSE;
    }

    rc = carrier_set_friend_label(getCarrier(env, thiz), friendId, label);
    (*env)->ReleaseStringUTFChars(env, jfriendId, friendId);
    (*env)->ReleaseStringUTFChars(env, jlabel, label);

    if (rc < 0) {
        logE("Call carrier_set_friend_label API error");
        setErrorCode(carrier_get_error());
        return JNI_FALSE;
    }
    return JNI_TRUE;
}

static
jboolean isFriend(JNIEnv* env, jobject thiz, jstring juserId)
{
    const char *userId;
    bool rc;

    assert(juserId);

    userId = (*env)->GetStringUTFChars(env, juserId, NULL);
    if (!userId) {
        setErrorCode(CARRIER_GENERAL_ERROR(ERROR_OUT_OF_MEMORY));
        return JNI_FALSE;
    }

    rc = carrier_is_friend(getCarrier(env, thiz), userId);
    (*env)->ReleaseStringUTFChars(env, juserId, userId);

    return (jboolean)rc;
}

static
jboolean addFriend(JNIEnv* env, jobject thiz, jstring jaddress, jstring jhello)
{
    const char *address;
    const char *hello;
    int rc;

    assert(jaddress);
    assert(jhello);

    address = (*env)->GetStringUTFChars(env, jaddress, NULL);
    if (!address) {
        setErrorCode(CARRIER_GENERAL_ERROR(ERROR_OUT_OF_MEMORY));
        return JNI_FALSE;
    }

    hello = (*env)->GetStringUTFChars(env, jhello, NULL);
    if (!hello) {
        (*env)->ReleaseStringUTFChars(env, jaddress, address);
        setErrorCode(CARRIER_GENERAL_ERROR(ERROR_OUT_OF_MEMORY));
        return JNI_FALSE;
    }

    rc = carrier_add_friend(getCarrier(env, thiz), address, hello);
    (*env)->ReleaseStringUTFChars(env, jaddress, address);
    (*env)->ReleaseStringUTFChars(env, jhello, hello);

    if (rc < 0) {
        logE("Call carrier_add_friend API error (0x%x)", carrier_get_error());
        setErrorCode(carrier_get_error());
        return JNI_FALSE;
    }
    return JNI_TRUE;
}

static
jboolean acceptFriend(JNIEnv* env, jobject thiz, jstring juserId)
{
    const char* userId;
    int rc;

    userId = (*env)->GetStringUTFChars(env, juserId, NULL);
    if (!userId) {
        setErrorCode(CARRIER_GENERAL_ERROR(ERROR_OUT_OF_MEMORY));
        return JNI_FALSE;
    }

    rc = carrier_accept_friend(getCarrier(env, thiz), userId);
    (*env)->ReleaseStringUTFChars(env, juserId, userId);

    if (rc < 0) {
        logE("Call carrier_accept_friend API error");
        setErrorCode(carrier_get_error());
        return JNI_FALSE;
    }
    return JNI_TRUE;
}

static
jboolean removeFriend(JNIEnv* env, jobject thiz, jstring jfriendId)
{
    const char *friendId;
    int rc;

    assert(jfriendId);

    friendId = (*env)->GetStringUTFChars(env, jfriendId, NULL);
    if (!friendId) {
        setErrorCode(CARRIER_GENERAL_ERROR(ERROR_OUT_OF_MEMORY));
        return JNI_FALSE;
    }

    rc = carrier_remove_friend(getCarrier(env, thiz), friendId);
    (*env)->ReleaseStringUTFChars(env, jfriendId, friendId);

    if (rc < 0) {
        logE("Call carrier_remove_friend API error");
        setErrorCode(carrier_get_error());
        return JNI_FALSE;
    }
    return JNI_TRUE;
}

static
void messageReceiptCallback(uint32_t msgid, CarrierReceiptState state, void *context)
{
    jobject jstate;
    jclass jclazz;
    jmethodID withError;
    int pushed;
    /* The reason for an Error receipt is only valid inside this callback
     * (mailbox permits: ERROR_NOT_FRIEND when the recipient's mailbox refused
     * it), so read it before anything else can touch the thread's error. */
    int err = (state == CarrierReceipt_Error) ? carrier_get_error() : 0;

    ARG(context, 0, JNIEnv*, env);
    ARG(context, 1, jobject, jhandler);
    free(context);

    pushed = pushLocalFrame(env);

    if (!newJavaReceiptState(env, state, &jstate)) {
        logE("Construct java ReceiptState object error");
        goto cleanup;
    }

    /* FriendMessageReceiptHandlerEx gets the error code; a plain
     * FriendMessageReceiptHandler (lambdas included) gets the old call. */
    withError = NULL;
    jclazz = (*env)->GetObjectClass(env, jhandler);
    if (jclazz) {
        withError = (*env)->GetMethodID(env, jclazz, "onReceipt",
                                        "(J"_W("ReceiptState;I)V"));
        if (!withError && (*env)->ExceptionCheck(env))
            (*env)->ExceptionClear(env);
        (*env)->DeleteLocalRef(env, jclazz);
    }

    if (withError) {
        (*env)->CallVoidMethod(env, jhandler, withError, (jlong)msgid, jstate, (jint)err);
    } else if (!callVoidMethod(env, NULL, jhandler, "onReceipt",
                        "(J"_W("ReceiptState;)V"), (jlong)msgid, jstate)) {
        logE("Call method 'void onReceipt(Long, ReceiptState)' error");
    }

    (*env)->DeleteLocalRef(env, jstate);

cleanup:
    popLocalFrame(env, pushed);
    (*env)->DeleteGlobalRef(env, jhandler);
}

static
jlong sendMessageWithReceipt(JNIEnv* env, jobject thiz, jstring jto, jbyteArray jmsg,
                            jobject jreceiptHandler)
{
    const char *to;
    jbyte *msg = NULL;
    jsize len;
    int64_t rc = -1;
    uint32_t msgid;
    jobject gjhandler = NULL;
    void **argv = NULL;

    assert(jto);
    assert(jmsg);

    to = (*env)->GetStringUTFChars(env, jto, NULL);
    if (!to) {
        setErrorCode(CARRIER_GENERAL_ERROR(ERROR_OUT_OF_MEMORY));
        return -1;
    }

    msg = (*env)->GetByteArrayElements(env, jmsg, NULL);
    if (!msg) {
        setErrorCode(CARRIER_GENERAL_ERROR(ERROR_OUT_OF_MEMORY));
        goto done;
    }
    len = (*env)->GetArrayLength(env, jmsg);
    assert(len);

    gjhandler = (*env)->NewGlobalRef(env, jreceiptHandler);
    if (!gjhandler) {
        setErrorCode(CARRIER_GENERAL_ERROR(ERROR_LANGUAGE_BINDING));
        goto done;
    }

    argv = (void**)calloc(1, sizeof(void*) * 4);
    if (!argv) {
        setErrorCode(CARRIER_GENERAL_ERROR(ERROR_OUT_OF_MEMORY));
        goto done;
    }
    argv[0] = getCarrierEnv(env, thiz);
    argv[1] = gjhandler;

    rc = carrier_send_friend_message(getCarrier(env, thiz), to, msg, len, &msgid,
                                 messageReceiptCallback,(void *)argv);
    if (rc < 0) {
        setErrorCode(carrier_get_error());
    } else {
        // The receipt callback owns these after a successful send.
        argv = NULL;
        gjhandler = NULL;
    }

done:
    free(argv);
    if (gjhandler) (*env)->DeleteGlobalRef(env, gjhandler);
    if (msg) (*env)->ReleaseByteArrayElements(env, jmsg, msg, JNI_ABORT);
    (*env)->ReleaseStringUTFChars(env, jto, to);
    return rc < 0 ? -1 : (jlong)msgid;
}

static
void friendInviteRspCallback(Carrier* carrier, const char* from, const char *bundle, int status,
                              const char* reason, const void* data, size_t length, void* context)
{
    jstring jfrom = NULL;
    jstring jreason = NULL;
    jstring jdata = NULL;
    int pushed;

    (void)carrier;
    (void)bundle;

    ARG(context, 0, JNIEnv*, env);
    ARG(context, 1, jobject, jhandler);
    free(context);

    pushed = pushLocalFrame(env);

    jfrom = newJavaStringFromCString(env, from);
    if (!jfrom)
        goto cleanup;

    if (status != 0)
        jreason = newJavaStringFromCString(env, reason ? reason : "");
    else
        jdata = newJavaStringFromBytes(env, data, length);

    if (!jreason && !jdata) {
        (*env)->DeleteLocalRef(env, jfrom);
        goto cleanup;
    }
    if (!callVoidMethod(env, NULL, jhandler, "onReceived",
                        "("_J("String;I")_J("String;")_J("String;)V"),
                        jfrom, status, jreason, jdata)) {
        logE("Call method 'void onReceived(String, int, String, String)' error");
    }

    (*env)->DeleteLocalRef(env, jfrom);
    if (jdata) (*env)->DeleteLocalRef(env, jdata);
    if (jreason) (*env)->DeleteLocalRef(env, jreason);

cleanup:
    popLocalFrame(env, pushed);
    (*env)->DeleteGlobalRef(env, jhandler);
}

static
jboolean inviteFriend(JNIEnv* env, jobject thiz, jstring jto, jstring jdata,
                      jobject jresponseHandler)
{
    const char* to = NULL;
    const char* data = NULL;
    jobject gjhandler = NULL;
    void** argv;
    int rc;

    assert(jto);
    assert(jdata);
    assert(jresponseHandler);

    to = (*env)->GetStringUTFChars(env, jto, NULL);
    data = (*env)->GetStringUTFChars(env, jdata, NULL);
    if (!to || !data) {
        setErrorCode(CARRIER_GENERAL_ERROR(ERROR_OUT_OF_MEMORY));
        goto errorExit;
    }

    gjhandler = (*env)->NewGlobalRef(env, jresponseHandler);
    if (!gjhandler) {
        setErrorCode(CARRIER_GENERAL_ERROR(ERROR_LANGUAGE_BINDING));
        goto errorExit;
    }

    argv = (void**)calloc(1, sizeof(void*) * 4);
    if (!argv) {
        setErrorCode(CARRIER_GENERAL_ERROR(ERROR_OUT_OF_MEMORY));
        goto errorExit;
    }
    argv[0] = getCarrierEnv(env, thiz);
    argv[1] = gjhandler;

    rc  = carrier_invite_friend(getCarrier(env, thiz), to, NULL, data, strlen(data) + 1,
                            friendInviteRspCallback, (void*)argv);

    (*env)->ReleaseStringUTFChars(env, jto, to);
    (*env)->ReleaseStringUTFChars(env, jdata, data);
    to = NULL;
    data = NULL;

    if (rc < 0) {
        logE("Call carrier_invite_friend API error");
        setErrorCode(carrier_get_error());
        free(argv);
        goto errorExit;
    }
    return JNI_TRUE;

errorExit:
    if (to) (*env)->ReleaseStringUTFChars(env, jto, to);
    if (data) (*env)->ReleaseStringUTFChars(env, jdata, data);
    if (gjhandler) (*env)->DeleteGlobalRef(env, gjhandler);
    return JNI_FALSE;
}

static
jboolean replyFriendInvite(JNIEnv* env, jobject thiz, jstring jto, jint jstatus,
                           jstring jreason, jstring jdata)
{
    const char *to = NULL;
    const char *reason = NULL;
    const char *data = NULL;
    int rc;

    assert(jto);
    assert(jstatus == 0 || (jstatus != 0 && jreason != NULL));
    assert((jstatus == 0 && jdata != NULL) || (jstatus != 0));

    to = (*env)->GetStringUTFChars(env, jto, NULL);
    if (!to) {
        setErrorCode(CARRIER_GENERAL_ERROR(ERROR_OUT_OF_MEMORY));
        return JNI_FALSE;
    }

    if (jstatus != 0) {
        reason = (*env)->GetStringUTFChars(env, jreason, NULL);
    } else {
        data   = (*env)->GetStringUTFChars(env, jdata, NULL);
    }

    if (!reason && !data) {
        (*env)->ReleaseStringUTFChars(env, jto, to);
        setErrorCode(CARRIER_GENERAL_ERROR(ERROR_OUT_OF_MEMORY));
        return JNI_FALSE;
    }

    rc  = carrier_reply_friend_invite(getCarrier(env, thiz), to, NULL, jstatus, reason,
                                  data, data ? strlen(data) + 1 : 0);

    (*env)->ReleaseStringUTFChars(env, jto, to);
    if (data)   (*env)->ReleaseStringUTFChars(env, jdata, data);
    if (reason) (*env)->ReleaseStringUTFChars(env, jreason, reason);

    if (rc < 0) {
        logE("Call carrier_reply_friend_invite API error");
        setErrorCode(carrier_get_error());
        return JNI_FALSE;
    }
    return JNI_TRUE;
}

static
jstring getVersion(JNIEnv* env, jclass clazz)
{
    const char *ver;
    jstring jver;

    (void)clazz;

    ver = carrier_get_version();
    jver = (*env)->NewStringUTF(env, ver);

    return jver;
}

static
jint getErrorCode(JNIEnv* env, jclass clazz)
{
    (void)env;
    (void)clazz;

    return _getErrorCode();
}

static const char* gClassName = "org/elastos/carrier/Carrier";
/* ---- AgentNet proto v2 ---- */

static
jbyteArray identitySign(JNIEnv *env, jobject thiz, jbyteArray jmessage)
{
    uint8_t signature[CARRIER_IDENTITY_SIGNATURE_BYTES];
    jbyte *message;
    jbyteArray result = NULL;
    jsize len;
    int rc;

    if (!jmessage || (len = (*env)->GetArrayLength(env, jmessage)) <= 0) {
        setErrorCode(CARRIER_GENERAL_ERROR(ERROR_INVALID_ARGS));
        return NULL;
    }
    message = (*env)->GetByteArrayElements(env, jmessage, NULL);
    if (!message) {
        setErrorCode(CARRIER_GENERAL_ERROR(ERROR_LANGUAGE_BINDING));
        return NULL;
    }
    rc = carrier_identity_sign(getCarrier(env, thiz), (const uint8_t *)message, (size_t)len, signature);
    (*env)->ReleaseByteArrayElements(env, jmessage, message, JNI_ABORT);
    if (rc < 0) {
        setErrorCode(carrier_get_error());
        return NULL;
    }
    result = (*env)->NewByteArray(env, CARRIER_IDENTITY_SIGNATURE_BYTES);
    if (!result) {
        setErrorCode(CARRIER_GENERAL_ERROR(ERROR_LANGUAGE_BINDING));
        return NULL;
    }
    (*env)->SetByteArrayRegion(env, result, 0, CARRIER_IDENTITY_SIGNATURE_BYTES, (const jbyte *)signature);
    return result;
}

static
jint identityVerify(JNIEnv *env, jclass clazz, jstring juserId, jbyteArray jmessage, jbyteArray jsignature)
{
    const char *userId;
    jbyte *message;
    uint8_t signature[CARRIER_IDENTITY_SIGNATURE_BYTES];
    jsize len;
    int rc;
    (void)clazz;

    if (!juserId || !jmessage || !jsignature ||
            (*env)->GetArrayLength(env, jsignature) != CARRIER_IDENTITY_SIGNATURE_BYTES ||
            (len = (*env)->GetArrayLength(env, jmessage)) <= 0)
        return -1;
    (*env)->GetByteArrayRegion(env, jsignature, 0, CARRIER_IDENTITY_SIGNATURE_BYTES, (jbyte *)signature);
    userId = (*env)->GetStringUTFChars(env, juserId, NULL);
    message = (*env)->GetByteArrayElements(env, jmessage, NULL);
    if (!userId || !message) {
        if (userId) (*env)->ReleaseStringUTFChars(env, juserId, userId);
        if (message) (*env)->ReleaseByteArrayElements(env, jmessage, message, JNI_ABORT);
        return -1;
    }
    rc = carrier_identity_verify(userId, (const uint8_t *)message, (size_t)len, signature);
    (*env)->ReleaseByteArrayElements(env, jmessage, message, JNI_ABORT);
    (*env)->ReleaseStringUTFChars(env, juserId, userId);
    return rc;
}

static
jbyteArray exportSecretKey(JNIEnv *env, jobject thiz)
{
    uint8_t secret[CARRIER_IDENTITY_SECRET_BYTES];
    jbyteArray result;

    if (carrier_export_secret_key(getCarrier(env, thiz), secret) < 0) {
        setErrorCode(carrier_get_error());
        return NULL;
    }
    result = (*env)->NewByteArray(env, CARRIER_IDENTITY_SECRET_BYTES);
    if (result)
        (*env)->SetByteArrayRegion(env, result, 0, CARRIER_IDENTITY_SECRET_BYTES, (const jbyte *)secret);
    else
        setErrorCode(CARRIER_GENERAL_ERROR(ERROR_LANGUAGE_BINDING));
    secureZero(secret, sizeof(secret));
    return result;
}

static
jboolean setClientInfo(JNIEnv *env, jobject thiz, jobject jinfo)
{
    CarrierClientInfo info;
    if (!jinfo || !getNativeClientInfo(env, jinfo, &info)) {
        setErrorCode(CARRIER_GENERAL_ERROR(ERROR_LANGUAGE_BINDING));
        return JNI_FALSE;
    }
    if (carrier_set_client_info(getCarrier(env, thiz), &info) < 0) {
        setErrorCode(carrier_get_error());
        return JNI_FALSE;
    }
    return JNI_TRUE;
}

static
jobject getClientInfo(JNIEnv *env, jobject thiz)
{
    CarrierClientInfo info;
    jobject jinfo;
    if (carrier_get_client_info(getCarrier(env, thiz), &info) < 0) {
        setErrorCode(carrier_get_error());
        return NULL;
    }
    if (!newJavaClientInfo(env, &info, &jinfo)) {
        setErrorCode(CARRIER_GENERAL_ERROR(ERROR_LANGUAGE_BINDING));
        return NULL;
    }
    return jinfo;
}

static
jobject getFriendClientInfo(JNIEnv *env, jobject thiz, jstring juserId)
{
    CarrierClientInfo info;
    jobject jinfo;
    const char *userId;
    int rc;

    userId = (*env)->GetStringUTFChars(env, juserId, NULL);
    if (!userId) {
        setErrorCode(CARRIER_GENERAL_ERROR(ERROR_LANGUAGE_BINDING));
        return NULL;
    }
    rc = carrier_get_friend_client_info(getCarrier(env, thiz), userId, &info);
    (*env)->ReleaseStringUTFChars(env, juserId, userId);
    if (rc < 0) {
        setErrorCode(carrier_get_error());
        return NULL;
    }
    if (!newJavaClientInfo(env, &info, &jinfo)) {
        setErrorCode(CARRIER_GENERAL_ERROR(ERROR_LANGUAGE_BINDING));
        return NULL;
    }
    return jinfo;
}

static
jboolean setSelfProfileExt(JNIEnv *env, jobject thiz, jobject jext)
{
    CarrierProfileExt ext;
    if (!jext || !getNativeProfileExt(env, jext, &ext)) {
        setErrorCode(CARRIER_GENERAL_ERROR(ERROR_LANGUAGE_BINDING));
        return JNI_FALSE;
    }
    if (carrier_set_self_profile_ext(getCarrier(env, thiz), &ext) < 0) {
        setErrorCode(carrier_get_error());
        return JNI_FALSE;
    }
    return JNI_TRUE;
}

static
jobject getSelfProfileExt(JNIEnv *env, jobject thiz)
{
    CarrierProfileExt ext;
    jobject jext;
    if (carrier_get_self_profile_ext(getCarrier(env, thiz), &ext) < 0) {
        setErrorCode(carrier_get_error());
        return NULL;
    }
    if (!newJavaProfileExt(env, &ext, &jext)) {
        setErrorCode(CARRIER_GENERAL_ERROR(ERROR_LANGUAGE_BINDING));
        return NULL;
    }
    return jext;
}

static
jobject getFriendProfileExt(JNIEnv *env, jobject thiz, jstring juserId)
{
    CarrierProfileExt ext;
    jobject jext;
    const char *userId;
    int rc;

    userId = (*env)->GetStringUTFChars(env, juserId, NULL);
    if (!userId) {
        setErrorCode(CARRIER_GENERAL_ERROR(ERROR_LANGUAGE_BINDING));
        return NULL;
    }
    rc = carrier_get_friend_profile_ext(getCarrier(env, thiz), userId, &ext);
    (*env)->ReleaseStringUTFChars(env, juserId, userId);
    if (rc < 0) {
        setErrorCode(carrier_get_error());
        return NULL;
    }
    if (!newJavaProfileExt(env, &ext, &jext)) {
        setErrorCode(CARRIER_GENERAL_ERROR(ERROR_LANGUAGE_BINDING));
        return NULL;
    }
    return jext;
}

/* The avatar URL a pending friend request carried (friendreq avatar_url,
 * 2026-11-01). NULL with error 0 when the SDK remembers no request from
 * userId (never received, or evicted after 32 newer requesters); NULL with
 * an error code otherwise. The punk id travels as UserInfo.gender of
 * onFriendRequest. */
static
jobject getFriendRequestProfileExt(JNIEnv *env, jobject thiz, jstring juserId)
{
    CarrierProfileExt ext;
    jobject jext;
    const char *userId;
    int rc;

    userId = (*env)->GetStringUTFChars(env, juserId, NULL);
    if (!userId) {
        setErrorCode(CARRIER_GENERAL_ERROR(ERROR_LANGUAGE_BINDING));
        return NULL;
    }
    rc = carrier_get_friend_request_profile_ext(getCarrier(env, thiz), userId, &ext);
    (*env)->ReleaseStringUTFChars(env, juserId, userId);
    if (rc < 0) {
        int err = carrier_get_error();
        setErrorCode(err == CARRIER_GENERAL_ERROR(ERROR_NOT_EXIST) ? 0 : err);
        return NULL;
    }
    if (!newJavaProfileExt(env, &ext, &jext)) {
        setErrorCode(CARRIER_GENERAL_ERROR(ERROR_LANGUAGE_BINDING));
        return NULL;
    }
    return jext;
}

static void setNetworkSuspended(JNIEnv *env, jobject thiz, jboolean suspended)
{
    HandlerContext *hc = getContext(env, thiz);
    if (hc && hc->nativeCarrier) {
        carrier_set_network_suspended(hc->nativeCarrier, suspended == JNI_TRUE);
    } else {
        logW("Cannot change Carrier network state without a native instance");
    }
}

static jboolean expressPullNow(JNIEnv *env, jobject thiz)
{
    HandlerContext *hc = getContext(env, thiz);

    (void)env;

    if (!hc || !hc->nativeCarrier) {
        setErrorCode(CARRIER_GENERAL_ERROR(ERROR_WRONG_STATE));
        return JNI_FALSE;
    }

    if (carrier_express_pull_now(hc->nativeCarrier) < 0) {
        setErrorCode(carrier_get_error());
        return JNI_FALSE;
    }

    return JNI_TRUE;
}

static jstring getExpressStatus(JNIEnv *env, jobject thiz)
{
    HandlerContext *hc = getContext(env, thiz);
    char buf[2048];
    int rc;

    if (!hc || !hc->nativeCarrier) {
        setErrorCode(CARRIER_GENERAL_ERROR(ERROR_WRONG_STATE));
        return NULL;
    }

    rc = carrier_get_express_status(hc->nativeCarrier, buf, sizeof(buf));
    if (rc < 0) {
        setErrorCode(carrier_get_error());
        return NULL;
    }
    buf[sizeof(buf) - 1] = 0;
    return (*env)->NewStringUTF(env, buf);
}

static JNINativeMethod gMethods[] = {
        /* AgentNet proto v2 */
        {"identity_sign",           "([B)[B",                                     (void *) identitySign        },
        {"identity_verify",         "("_J("String;")"[B[B)I",                      (void *) identityVerify      },
        {"export_secret_key",       "()[B",                                       (void *) exportSecretKey     },
        {"set_client_info",         "("_W("ClientInfo;)Z"),                       (void *) setClientInfo       },
        {"get_client_info",         "()"_W("ClientInfo;"),                        (void *) getClientInfo       },
        {"get_friend_client_info",  "("_J("String;")")"_W("ClientInfo;"),          (void *) getFriendClientInfo },
        {"set_self_profile_ext",    "("_W("ProfileExt;)Z"),                       (void *) setSelfProfileExt   },
        {"get_self_profile_ext",    "()"_W("ProfileExt;"),                        (void *) getSelfProfileExt   },
        {"get_friend_profile_ext",  "("_J("String;")")"_W("ProfileExt;"),          (void *) getFriendProfileExt },
        {"get_friend_request_profile_ext", "("_J("String;")")"_W("ProfileExt;"),   (void *) getFriendRequestProfileExt },
        {"native_init",        "("_W("Carrier$Options;")_W("Carrier$Callbacks;)Z"),
                                                                   (void *) carrierInit        },
        {"native_run",         "(I)Z",                             (void *) carrierRun         },
        {"native_kill",        "()V",                              (void *) carrierKill        },
        {"native_set_network_suspended", "(Z)V",                    (void *) setNetworkSuspended },
        {"native_express_pull_now", "()Z",                          (void *) expressPullNow     },
        {"get_express_status", "()"_J("String;"),                  (void *) getExpressStatus   },
        {"get_address",        "()"_J("String;"),                  (void *) getAddress         },
        {"get_node_id",        "()"_J("String;"),                  (void *) getNodeId          },
        {"create_identity_auth_proof", "([B[B)[B",                 (void *) createIdentityAuthProof },
        {"set_nospam",         "([B)Z",                            (void *) setNospam          },
        {"get_nospam",         "()[B",                             (void *) getNospam          },
        {"set_self_info",      "("_W("UserInfo;)Z"),               (void *) setSelfInfo        },
        {"get_self_info",      "()"_W("UserInfo;"),                (void *) getSelfInfo        },
        {"set_presence",       "("_W("PresenceStatus;)Z"),         (void *) setPresence        },
        {"get_presence",       "()"_W("PresenceStatus;"),          (void *) getPresence        },
        {"is_ready",           "()Z",                              (void *) isReady            },
        {"get_friends",        "("_W("FriendsIterator;")_J("Object;)Z"), (void *) getFriends   },
        {"get_friend",         "("_J("String;)")_W("FriendInfo;"), (void *) getFriend          },
        {"label_friend",       "("_J("String;")_J("String;)Z"),    (void *) labelFriend        },
        {"is_friend",          "("_J("String;)Z"),                 (void *) isFriend           },
        {"add_friend",         "("_J("String;")_J("String;)Z"),    (void *) addFriend          },
        {"accept_friend",      "("_J("String;)Z"),                 (void *) acceptFriend       },
        {"remove_friend",      "("_J("String;)Z"),                 (void *) removeFriend       },
        {"send_message_with_receipt", "("_J("String;[B")_W("FriendMessageReceiptHandler;)J"),     \
                                                                   (void *) sendMessageWithReceipt },
        {"friend_invite",      "("_J("String;")_J("String;")_W("FriendInviteResponseHandler;)Z"), \
                                                                   (void*)inviteFriend         },
        {"reply_friend_invite","("_J("String;I")_J("String;")_J("String;)Z"),\
                                                                   (void*)replyFriendInvite    },
        {"get_version",        "()"_J("String;"),                  (void*)getVersion           },
        {"get_error_code",     "()I",                              (void*)getErrorCode         }
};

int registerCarrierMethods(JNIEnv* env)
{
    return registerNativeMethods(env, gClassName,
                                 gMethods,
                                 sizeof(gMethods) / sizeof(gMethods[0]));
}

void unregisterCarrierMethods(JNIEnv* env)
{
    jclass clazz = (*env)->FindClass(env, gClassName);
    if (clazz)
        (*env)->UnregisterNatives(env, clazz);
}
