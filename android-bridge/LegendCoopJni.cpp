// Cross-platform Android NDK JNI adapter sharing the exact same C++17 legend_coop_core
// library with the iOS app so iOS <-> Android Host/Join works over identical LBC1 UDP packets.

#ifdef __ANDROID__
#include <jni.h>
#endif

#include "CoopMemoryBridge.h"
#include "LegendRomConstants.h"

#include <cstring>
#include <memory>
#include <string>

namespace {
std::unique_ptr<legend::CoopMemoryBridge> gAndroidCoopBridge;
}

#ifdef __ANDROID__
extern "C" {

JNIEXPORT void JNICALL
Java_me_magnum_melonds_legend_LegendCoopClient_nativeInit(JNIEnv* env, jobject /*thiz*/, jstring trainerName) {
    if (!gAndroidCoopBridge) {
        gAndroidCoopBridge = std::make_unique<legend::CoopMemoryBridge>(legend::PlatformKind::Android);
    }
    if (trainerName) {
        const char* utf = env->GetStringUTFChars(trainerName, nullptr);
        gAndroidCoopBridge->SetLocalTrainerName(utf ? utf : "Android");
        env->ReleaseStringUTFChars(trainerName, utf);
    }
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_legend_LegendCoopClient_nativeSetCharacterProfile(
    JNIEnv* /*env*/,
    jobject /*thiz*/,
    jint trainerGender,
    jint avatarGraphicId,
    jint trainerAvatarClass
) {
    if (gAndroidCoopBridge) {
        gAndroidCoopBridge->SetLocalCharacterProfile(
            static_cast<uint8_t>(trainerGender & 0xFF),
            static_cast<uint16_t>(avatarGraphicId & 0xFFFF),
            static_cast<uint8_t>(trainerAvatarClass & 0xFF)
        );
    }
}

JNIEXPORT jboolean JNICALL
Java_me_magnum_melonds_legend_LegendCoopClient_nativeStartHost(
    JNIEnv* env,
    jobject /*thiz*/,
    jint udpPort,
    jstring roomCode,
    jboolean enableLevelSync,
    jboolean enableWildSync,
    jint difficultyTier
) {
    if (!gAndroidCoopBridge) return JNI_FALSE;
    const char* code = roomCode ? env->GetStringUTFChars(roomCode, nullptr) : "LB2000";
    auto tier = static_cast<legend::CoopDifficultyTier>(difficultyTier >= 0 && difficultyTier <= 2 ? difficultyTier : 1);
    bool ok = gAndroidCoopBridge->StartHost(
        static_cast<uint16_t>(udpPort),
        code ? code : "LB2000",
        enableLevelSync == JNI_TRUE,
        enableWildSync == JNI_TRUE,
        tier
    );
    if (roomCode) env->ReleaseStringUTFChars(roomCode, code);
    return ok ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL
Java_me_magnum_melonds_legend_LegendCoopClient_nativeJoinRoom(
    JNIEnv* env,
    jobject /*thiz*/,
    jstring hostIp,
    jint hostPort,
    jbyteArray guestEventWork,
    jint guestBadgeMask,
    jint guestConfig0
) {
    if (!gAndroidCoopBridge || !hostIp) return JNI_FALSE;
    const char* ip = env->GetStringUTFChars(hostIp, nullptr);
    legend::PeerEndpoint ep{ip ? ip : "", static_cast<uint16_t>(hostPort)};
    env->ReleaseStringUTFChars(hostIp, ip);

    uint8_t evBuf[legend::RomConstants::kEventWorkSize] = {};
    if (guestEventWork && env->GetArrayLength(guestEventWork) >= static_cast<jsize>(sizeof(evBuf))) {
        env->GetByteArrayRegion(guestEventWork, 0, sizeof(evBuf), reinterpret_cast<jbyte*>(evBuf));
    }
    bool ok = gAndroidCoopBridge->JoinRoom(
        ep,
        evBuf,
        static_cast<uint8_t>(guestBadgeMask & 0xFF),
        static_cast<uint16_t>(guestConfig0 & 0xFFFF)
    );
    return ok ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_legend_LegendCoopClient_nativeOnVBlankFrame(JNIEnv* /*env*/, jobject /*thiz*/, jint frameCounter) {
    if (gAndroidCoopBridge) {
        gAndroidCoopBridge->OnVBlankFrame(static_cast<uint32_t>(frameCounter));
    }
}

JNIEXPORT jboolean JNICALL
Java_me_magnum_melonds_legend_LegendCoopClient_nativeIsSaveStateAllowed(JNIEnv* /*env*/, jobject /*thiz*/) {
    if (!gAndroidCoopBridge) return JNI_TRUE;
    return gAndroidCoopBridge->IsSaveStateAllowed() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_legend_LegendCoopClient_nativeLeaveRoom(JNIEnv* env, jobject /*thiz*/, jbyteArray outMergedEventWork) {
    if (!gAndroidCoopBridge) return;
    uint8_t merged[legend::RomConstants::kEventWorkSize] = {};
    gAndroidCoopBridge->LeaveRoom(merged);
    if (outMergedEventWork && env->GetArrayLength(outMergedEventWork) >= static_cast<jsize>(sizeof(merged))) {
        env->SetByteArrayRegion(outMergedEventWork, 0, sizeof(merged), reinterpret_cast<const jbyte*>(merged));
    }
}

} // extern "C"
#endif
