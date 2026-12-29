#pragma once
// Generated from GD 2.2091 Windows bindings; one canonical name per union.
#define FWC_GAME_STATE_FIELDS(X) \
    X(m_cameraZoom) X(m_targetCameraZoom) X(m_cameraOffset) X(m_cameraOffsetTarget) \
    X(m_lastCameraTarget) X(m_lastCameraOffset) X(m_cameraDeltaPosition) X(m_staticCameraStart) \
    X(m_staticCameraPosition) X(m_staticCameraTarget) X(m_staticExitOffset) X(m_appliedStaticExitOffset) \
    X(m_staticStartVelocity) X(m_staticCameraDuration) X(m_staticTransitionProgress) X(m_lastStaticTransitionProgress) \
    X(m_staticFollowEasing) X(m_staticFollow) X(m_staticFollowGroup) X(m_staticCameraActive) \
    X(m_staticExitPending) X(m_staticExitDuration) X(m_staticExitEasingRate) X(m_staticExitEasing) \
    X(m_staticSmoothVelocity) X(m_staticSmoothVelocityMod) X(m_staticExitStartOffset) X(m_unkPoint25) \
    X(m_internalCameraOffset) X(m_internalCameraOffsetTarget) X(m_lastInternalCameraOffsetTarget) X(m_unkPoint29) \
    X(m_dualStaticCamera) X(m_gameplayOffsetX) X(m_gameplayOffsetXDontZoom) X(m_gameplayOffsetY) \
    X(m_gameplayOffsetYDontZoom) X(m_snapInternalCameraOffset) X(m_middleGroundOffsetY) X(m_middleGroundOffsetYTarget) \
    X(m_middleGroundOffsetYDuration) X(m_cameraMoveXActive) X(m_cameraMoveYActive) X(m_cameraPadding) \
    X(m_cameraEasing) X(m_unkInt5) X(m_unkInt6) X(m_unkInt7) \
    X(m_unkInt8) X(m_unkInt9) X(m_flyCameraY) X(m_lastModeHeight) \
    X(m_lastCameraZoom) X(m_zoomDuration) X(m_portalY) X(m_portalYDuringZoom) \
    X(m_gravityRelated) X(m_cameraCenterY) X(m_cameraMoveYTarget) X(m_flyCameraTargetY) \
    X(m_unkInt15) X(m_flyGroundActive) X(m_isFreeMode) X(m_disableCameraGridSnap) \
    X(m_backgroundSpeedX) X(m_backgroundSpeedY) X(m_middlegroundSpeedX) X(m_middlegroundSpeedY) \
    X(m_cameraAngle) X(m_targetCameraAngle) X(m_playerStreakBlend) X(m_timeWarp) \
    X(m_queuedTimeWarp) X(m_timeWarpRelated) X(m_currentChannel) X(m_rotateChannel) \
    X(m_spawnChannelRelated0) X(m_spawnChannelRelated1) X(m_totalTime) X(m_levelTime) \
    X(m_bestTime) X(m_commandIndex) X(m_unkUint3) X(m_currentProgress) \
    X(m_stepCommandIndex) X(m_positionHistoryTime) X(m_positionHistoryClock) X(m_areaEffectCounter) \
    X(m_advancedFollowCounter) X(m_cameraPosition) X(m_isFlipped) X(m_levelFlipProgress) \
    X(m_inSecondHalfOfFlipAnimation) X(m_isFlipping) X(m_isDualMode) X(m_dualAnimationProgress) \
    X(m_tweenActions) X(m_cameraEdgeValue0) X(m_cameraEdgeValue1) X(m_cameraEdgeValue2) \
    X(m_cameraEdgeValue3) X(m_gameObjectPhysics) X(m_positionHistory) X(m_unkUint10) \
    X(m_positionHistoryIndex) X(m_cameraHistorySlot) X(m_cameraStepDiff) X(m_backgroundWidth) \
    X(m_timeModRelated) X(m_timeModRelated2) X(m_activatedObjectIDs) X(m_teleportCameraEaseTimer) \
    X(m_lastCameraEase) X(m_cameraLastPosition) X(m_player1GoingSideways) X(m_player1GoingLeft) \
    X(m_audioOnDeath) X(m_respawnTime) X(m_noDeathSFX) X(m_cameraShakeEnabled) \
    X(m_cameraShakeDuration) X(m_cameraShakeStrength) X(m_cameraShakeInterval) X(m_lastShakeTime) \
    X(m_cameraShakeOffset) X(m_dualRelated) X(m_gameEventTriggers) X(m_gameEventCounts) \
    X(m_enterEffectInstanceVectors) X(m_exitEffectInstanceVectors) X(m_enterChannelMap) X(m_exitChannelMap) \
    X(m_moveEffectInstances) X(m_rotateEffectInstances) X(m_scaleEffectInstances) X(m_fadeEffectInstances) \
    X(m_tintEffectInstances) X(m_unsortedAreaEffects) X(m_advancedFollowNeedsSort) X(m_advanceFollowInstances) \
    X(m_dynamicMoveActions) X(m_dynamicRotateActions) X(m_instantExitStaticCameraX) X(m_instantExitStaticCameraY) \
    X(m_maxPortalY) X(m_sfxTriggerChannels) X(m_proximityVolumeRelated) X(m_songChannelStates) \
    X(m_songTriggerStateVectors) X(m_sfxTriggerStates) X(m_mainSongStopped) X(m_background) \
    X(m_ground) X(m_middleground) X(m_unlinkDualGravity) X(m_points) \
    X(m_hasObtainedPoints) X(m_pauseCounter) X(m_pauseBufferTimer)
