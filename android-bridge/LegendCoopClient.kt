package me.magnum.melonds.legend

/**
 * Drop-in Kotlin bridge for PokemonLegendBlack2-Android (melonDS core) so Android phones
 * can Host for iOS or Join an iOS Host over the exact same LBC1 UDP protocol (port 39452).
 */
class LegendCoopClient {
    companion object {
        const val DEFAULT_COOP_UDP_PORT = 39452
        const val EVENT_WORK_SIZE = 0x04DE

        init {
            System.loadLibrary("legend_coop_android")
        }
    }

    external fun nativeInit(trainerName: String)
    external fun nativeSetCharacterProfile(
        trainerGender: Int,
        avatarGraphicId: Int,
        trainerAvatarClass: Int = 0
    )
    external fun nativeStartHost(
        udpPort: Int = DEFAULT_COOP_UDP_PORT,
        roomCode: String,
        enableLevelSync: Boolean = true,
        enableWildSync: Boolean = true,
        difficultyTier: Int = 1
    ): Boolean

    external fun nativeJoinRoom(
        hostIp: String,
        hostPort: Int = DEFAULT_COOP_UDP_PORT,
        guestEventWork: ByteArray = ByteArray(EVENT_WORK_SIZE),
        guestBadgeMask: Int = 0,
        guestConfig0: Int = 0
    ): Boolean

    external fun nativeOnVBlankFrame(frameCounter: Int)
    external fun nativeIsSaveStateAllowed(): Boolean
    external fun nativeLeaveRoom(outMergedEventWork: ByteArray = ByteArray(EVENT_WORK_SIZE))
}
