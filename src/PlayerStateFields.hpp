#pragma once
#include <cstddef>
// GD 2.2091 PlayerObject value state, using the installed Geode binding names.
// No CCNode bytes, vtables, owning sprite/particle pointers or scene managers
// are copied. Owning Cocos collections are handled separately by contents.
// Preserve every declared PlayerObject value field, including animation and
// visibility caches. Native owning node/manager pointers keep their lifecycle;
// collection contents and pending checkpoint references are captured separately.
#define FWC_TRIAL_MOTION_FIELDS(X) \
    X(m_wasTeleported) X(m_fixGravityBug) X(m_reverseSync) X(m_yVelocityBeforeSlope) \
    X(m_dashX) X(m_dashY) X(m_dashAngle) X(m_dashStartTime) \
    X(m_slopeStartTime) X(m_justPlacedStreak) X(m_lastCollisionBottom) X(m_lastCollisionTop) \
    X(m_lastCollisionLeft) X(m_lastCollisionRight) X(m_prevCollisionBottom) X(m_prevCollisionTop) \
    X(m_slopeAngle) X(m_slopeSlidingMaybeRotated) X(m_quickCheckpointMode) X(m_maybeSavedPlayerFrame) \
    X(m_scaleXRelated2) X(m_groundYVelocity) X(m_yVelocityRelated) X(m_scaleXRelated3) \
    X(m_collidingBetweenSteps) X(m_scaleXRelated4) X(m_scaleXRelated5) X(m_isCollidingWithSlope) \
    X(m_isBallRotating) X(m_noPotentialSlope) X(m_slopeCenterOffset) X(m_collidingWithSlopeId) \
    X(m_slopeIsDownhill) X(m_slopeAngleRadians) X(m_potentialSlopeMap) X(m_rotateObjectsRelated) X(m_rotationSpeed) \
    X(m_rotateSpeed) X(m_isRotating) X(m_ballSpinning) X(m_hasGlow) \
    X(m_isHidden) X(m_ghostType) X(m_speedMultiplier) X(m_yStart) \
    X(m_gravity) X(m_trailingParticleLife) X(m_unk648) X(m_gameModeChangedTime) \
    X(m_ringJumpedSincePress) X(m_maybeReducedEffects) X(m_hasStartedFalling) X(m_shouldTryPlacingCheckpoint) \
    X(m_playEffects) X(m_maybeCanRunIntoBlocks) X(m_hasGroundParticles) X(m_hasShipParticles) \
    X(m_landedSinceFlip) X(m_checkpointTimeout) X(m_lastCheckpointTime) X(m_lastJumpTime) \
    X(m_lastFlipTime) X(m_flashTime) X(m_flashDuration) X(m_flashDelay) \
    X(m_flashMainColor) X(m_flashSecondColor) X(m_lastSpiderFlipTime) X(m_unkBool5) \
    X(m_maybeIsVehicleGlowing) X(m_switchWaveTrailColor) X(m_practiceDeathEffect) X(m_accelerationOrSpeed) \
    X(m_snapDistance) X(m_usedRingThisStep) X(m_usedRings) X(m_onFlyCheckpointTries) \
    X(m_specialGroundHit) X(m_useLandParticles0) X(m_landParticlesAngle) X(m_landParticlesGravityY) \
    X(m_playerStreak) X(m_streakStrokeWidth) X(m_disableStreakTint) X(m_alwaysShowStreak) \
    X(m_shipStreakType) X(m_slopeRotation) X(m_currentSlopeYVelocity) X(m_lastSlopeSnapY) \
    X(m_lastSlopeSnapOffset) X(m_lastSlopeSnapAtFarEdge) X(m_lastSlopeSnapAtNearEdge) X(m_isAccelerating) \
    X(m_isCurrentSlopeTop) X(m_collidedTopMinY) X(m_collidedBottomMaxY) X(m_collidedLeftMaxX) \
    X(m_collidedRightMinX) X(m_fadeOutStreak) X(m_canPlaceCheckpoint) X(m_originalMainColor) \
    X(m_originalSecondColor) X(m_hasCustomGlowColor) X(m_glowColor) X(m_maybeIsColliding) \
    X(m_jumpBuffered) X(m_stateRingJump) X(m_wasJumpBuffered) X(m_wasRobotJump) \
    X(m_stateJumpBuffered) X(m_statePreJump) X(m_touchedRing) X(m_touchedCustomRing) \
    X(m_touchedGravityPortal) X(m_brokeBlockSincePress) X(m_jumpRelatedAC2) X(m_touchedPad) \
    X(m_yVelocity) X(m_fallSpeed) X(m_isOnSlope) X(m_wasOnSlope) \
    X(m_slopeVelocity) X(m_slopeResnapped) X(m_isShip) X(m_isBird) \
    X(m_isBall) X(m_isDart) X(m_isRobot) X(m_isSpider) \
    X(m_isUpsideDown) X(m_isDead) X(m_isOnGround) X(m_isGoingLeft) \
    X(m_isSideways) X(m_isSwing) X(m_reverseCooldown) X(m_maybeReverseSpeed) \
    X(m_reverseSyncStep) X(m_ballRollSpeed) X(m_isDashing) X(m_dashFireFrame) \
    X(m_groundObjectMaterial) X(m_vehicleSize) X(m_playerSpeed) X(m_lastPlayerPos) \
    X(m_lastPortalPos) X(m_lastRotation) X(m_touchingGround) X(m_lastLandTime) \
    X(m_decelerationRamp) X(m_isRising) X(m_lastGroundXDeltaTime) X(m_decreaseBoostSlide) \
    X(m_unkA29) X(m_isLocked) X(m_controlsDisabled) X(m_lastGroundedPos) \
    X(m_touchedRings) X(m_hasEverJumped) X(m_hasEverHitRing) X(m_playerColor1) \
    X(m_playerColor2) X(m_position) X(m_isSecondPlayer) X(m_unkA99) \
    X(m_totalTime) X(m_isBeingSpawnedByDualPortal) X(m_audioScale) X(m_unkAngle1) \
    X(m_diagonalYStep) X(m_defaultMiniIcon) X(m_swapColors) X(m_switchDashFireColor) \
    X(m_followRelated) X(m_playerFollowFloats) X(m_followSampleTimer) X(m_stateOnGround) \
    X(m_unusedFloatA80) X(m_stateBoostY) X(m_stateBoostX) X(m_stateNoWallPush) \
    X(m_stateScale) X(m_platformerXVelocity) X(m_holdingRight) X(m_holdingLeft) \
    X(m_leftPressedFirst) X(m_platformXMove) X(m_hasPlatformMomentum) X(m_platformMomentum) \
    X(m_forcedSlopeSlide) X(m_isSliding) X(m_slopeSpeedBonus) X(m_isOnIce) \
    X(m_platformRideTime) X(m_wasTouchingGround) X(m_wasCollidingTopOrBottom) X(m_slopeJumpCount) \
    X(m_slopeJumpResetTime) X(m_changedDirectionsTime) X(m_slopeEndTime) X(m_isMoving) \
    X(m_forcedSlideLeft) X(m_forcedSlideRight) X(m_lastSlideLeft) X(m_slideSlopeAngle) \
    X(m_unkUnused2) X(m_isPlatformer) X(m_stateNoAutoJump) X(m_stateDartSlide) \
    X(m_stateHitHead) X(m_stateFlipGravity) X(m_gravityMod) X(m_stateForce) \
    X(m_stateForceVector) X(m_affectedByForces) X(m_touchedForceIds) X(m_lastMovedTime) \
    X(m_playerSpeedAC) X(m_fixRobotJump) X(m_holdingButtons) X(m_inputsLocked) \
    X(m_currentRobotAnimation) X(m_gv0123) X(m_iconRequestID) X(m_unkUnused) \
    X(m_isOutOfBounds) X(m_fallStartY) X(m_disablePlayerSqueeze) X(m_robotAnimation1Enabled) \
    X(m_robotAnimation2Enabled) X(m_spiderAnimationEnabled) X(m_ignoreDamage) X(m_enable22Changes) \
    X(m_enableImpulseFix)


namespace fwc {
#define FWC_COUNT_PLAYER_FIELD(name) + 1
inline constexpr std::size_t PlayerStateFieldCount=0 FWC_TRIAL_MOTION_FIELDS(FWC_COUNT_PLAYER_FIELD);
#undef FWC_COUNT_PLAYER_FIELD
}
