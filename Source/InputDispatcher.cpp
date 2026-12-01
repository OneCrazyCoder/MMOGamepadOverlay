//------------------------------------------------------------------------------
//	Originally written by Taron Millet, except where otherwise noted
//------------------------------------------------------------------------------

#include "InputDispatcher.h"

#include "HotspotMap.h"
#include "InputMap.h"
#include "Profile.h"
#include "TargetApp.h"
#include "WindowManager.h"

// Forward declares of functions defined in Main.cpp for main loop update
void mainTimerUpdate();

namespace InputDispatcher
{

// Uncomment this to print out SendInput events to debug window
//#define INPUT_DISPATCHER_DEBUG_PRINT_SENT_INPUT
// Uncomment this along with the above to also print mouse movement
//#define INPUT_DISPATCHER_DEBUG_PRINT_SENT_MOUSE_MOTION
// Uncomment this to stop sending actual input (can still print via above)
//#define INPUT_DISPATCHER_SIMULATION_ONLY

//------------------------------------------------------------------------------
// Const Data
//------------------------------------------------------------------------------

enum {
kMouseMaxSpeed = 256,
kMouseToPixelDivisor = 8192,
kMouseMaxAccelVel = 32768,
kMouseMaxClickMoveDistSq = 500,
kMouseLookMaxCursorDeviation = 5,
kMaxMouseLookFailCount = 4,
kMouseLookCursorLeeway = 150,
kMouseLookCursorPosReCheckRate = 1000,
kVKeyModsMask = 0x1F00,
kVKeyForMouseLookFlag = 0x2000, // bit reserved by vkKeyScan() but ignored here
kVKeyHoldFlag = 0x4000, // bit unused by VkKeyScan()
kVKeyReleaseFlag = 0x8000, // bit unused by VkKeyScan()
kVKeyForceReleaseFlag = kVKeyHoldFlag | kVKeyReleaseFlag,
MOUSEEVENTF_MOVEABSOLUTE =
	MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK,
};

enum EOutputMode
{
	eOutputMode_None,
	eOutputMode_MouseOnly,
	eOutputMode_NeedCursor,
	eOutputMode_Full,
};

enum EAutoRunMode
{
	eAutoRunMode_Off,
	eAutoRunMode_Queued,
	eAutoRunMode_Started,
	eAutoRunMode_Active,
	eAutoRunMode_StartLockX,
	eAutoRunMode_StartLockY,
	eAutoRunMode_StartLockXY,
	eAutoRunMode_HoldingLockX,
	eAutoRunMode_HoldingLockY,
	eAutoRunMode_HoldingLockXY,
	eAutoRunMode_LockedX,
	eAutoRunMode_LockedY,
	eAutoRunMode_LockedXY,
};

enum EMouseLookStartStyle
{
	eMouseLookStartStyle_ImmediateJumpToCenter,
	eMouseLookStartStyle_MoveThenJumpToCenter,
	eMouseLookStartStyle_MoveThenJumpToOrigin,
	eMouseLookStartStyle_ImmediateLockToOrigin,
	eMouseLookStartStyle_ContinuousMotion,
};

enum EMouseLookState
{
	eMouseLookState_Off,
	eMouseLookState_WaitForGameJump,
	eMouseLookState_Throttle,
	eMouseLookState_Verify,
	eMouseLookState_Stable,
};


//------------------------------------------------------------------------------
// Local Structures
//------------------------------------------------------------------------------

struct Input : public INPUT
{ Input() { ZeroMemory(this, sizeof(INPUT)); } };

struct ZERO_INIT(KeyWantDownStatus)
{ s16 depth : 8; s16 queued : 7; u16 pressed : 1; };
typedef VectorMap<u16, KeyWantDownStatus> KeysWantDownMap;

struct ZERO_INIT(DispatchTask)
{
	Command cmd;
	int progress;
	int queuedTime;
	bool hasMouseJump;
	bool hasMouseClick;
	bool slow;
};


//------------------------------------------------------------------------------
// Config
//------------------------------------------------------------------------------

struct ZERO_INIT(Config)
{
	std::vector<u8> safeAsyncKeys;
	double cursorDeadzone;
	double cursorRange;
	double cursorCurve;
	double cursorAccel;
	double mouseLookDeadzone;
	double mouseLookRange;
	double mouseLookCurve;
	double mouseLookAccel;
	double mouseWheelDeadzone;
	double mouseWheelRange;
	double moveDeadzone;
	double moveLookDeadzone;
	double moveLookRange;
	double moveStraightBias;
	EMouseLookStartStyle lookStartStyle;
	EMouseLookStartStyle turnStartStyle;
	int maxTaskQueuedTime; // tasks older than this in queue are skipped
	int chatBoxPostFirstKeyDelay;
	int chatBoxPostEnterDelay;
	int cursorXSpeed;
	int cursorYSpeed;
	int mouseLookXSpeed;
	int mouseLookYSpeed;
	int moveLookSpeed;
	int mouseWheelSpeed;
	int mouseWheelJumpDelayTimePerStep;
	int mouseLookIdleResetTime;
	int mouseLookStartThrottleDistance;
	int mouseTurnStartThrottleDistance;
	int mouseLookThrottleSteps;
	int baseKeyReleaseLockTime;
	int mouseClickLockTime;
	int mouseReClickLockTime;
	int mouseLookMinHoldTime;
	int mouseLookQuickTurnToLook;
	int mouseLookQuickLookToTurn;
	int minModKeyChangeTime;
	int mouseJumpDelayTime;
	int cancelAutoRunDeadzone;
	int mouseDPadAccel;
	bool mouseLookResetOnChatBox;
	bool useScanCodes;

	void load()
	{
		const double aCursorSpeedMult =
			sqrt(GetSystemMetrics(SM_CYSCREEN) / 720.0);
		maxTaskQueuedTime = Profile::getInt(
			"System", "MaxKeyQueueTime", 1000);
		chatBoxPostFirstKeyDelay = Profile::getInt(
			"System", "ChatBoxStartDelay", 0);
		chatBoxPostEnterDelay = Profile::getInt(
			"System", "ChatBoxEndDelay", 0);
		baseKeyReleaseLockTime = max(0, Profile::getInt(
			"System", "MinKeyHoldTime", 20));
		minModKeyChangeTime = max(0, Profile::getInt(
			"System", "MinModKeyChangeTime", 50));
		mouseClickLockTime = max(0, Profile::getInt(
			"Mouse", "MinButtonClickTime", 25));
		mouseReClickLockTime = max(0, Profile::getInt(
			"Mouse", "MinReClickTime", 0));
		mouseJumpDelayTime = max(0, Profile::getInt(
			"Mouse", "JumpDelayTime", 25));
		mouseLookMinHoldTime = max(0, Profile::getInt(
			"Mouse", "MaxButtonClickTime", 250));
		useScanCodes = Profile::getBool(
			"System", "UseScanCodes", false);
		cursorXSpeed = cursorYSpeed = Profile::getInt(
			"Mouse", "CursorSpeed", 100);
		cursorXSpeed = int(Profile::getInt(
			"Mouse", "CursorXSpeed", cursorXSpeed) * aCursorSpeedMult);
		cursorYSpeed = int(Profile::getInt(
			"Mouse", "CursorYSpeed", cursorYSpeed) * aCursorSpeedMult);
		cursorDeadzone = clamp(Profile::getInt(
			"Mouse", "CursorDeadzone", 25), 0, 100) / 100.0;
		cursorRange = clamp(Profile::getInt(
			"Mouse", "CursorSaturation", 100), cursorDeadzone, 100) / 100.0;
		cursorRange = max(0.0, cursorRange - cursorDeadzone);
		cursorCurve = max(Profile::getFloat(
			"Mouse", "CursorResponseCurve", 1.0), 0.1);
		cursorAccel = Profile::getInt(
			"Mouse", "CursorAccel", 33) * 4.0 / kMouseMaxAccelVel;
		mouseLookXSpeed = mouseLookYSpeed = Profile::getInt(
			"Mouse", "CameraSpeed", 100);
		mouseLookXSpeed = Profile::getInt(
			"Mouse", "CameraXSpeed", mouseLookXSpeed);
		mouseLookYSpeed = Profile::getInt(
			"Mouse", "CameraYSpeed", mouseLookYSpeed);
		moveLookSpeed = Profile::getInt(
			"Mouse", "MoveLookSpeed", 25);
		mouseLookDeadzone = clamp(Profile::getInt(
			"Mouse", "CameraDeadzone", 25), 0, 100) / 100.0;
		mouseLookRange = clamp(Profile::getInt(
			"Mouse", "CameraSaturation", 100), mouseLookDeadzone, 100) / 100.0;
		mouseLookRange = max(0.0, mouseLookRange - mouseLookDeadzone);
		mouseLookCurve = max(Profile::getFloat(
			"Mouse", "CameraResponseCurve", 1.0), 0.1);
		mouseLookAccel = Profile::getInt(
			"Mouse", "CameraAccel", 0) * 4.0 /  kMouseMaxAccelVel;
		moveLookDeadzone = clamp(Profile::getInt(
			"Mouse", "CameraDeadzone", 25), 0, 100) / 100.0;
		moveLookRange = clamp(Profile::getInt(
			"Mouse", "CameraSaturation", 100), moveLookDeadzone, 100) / 100.0;
		moveLookRange = max(0.0, moveLookRange - moveLookDeadzone);
		mouseDPadAccel = clamp(Profile::getInt(
			"Mouse", "DigitalAccel", 50), 0, 255);
		mouseWheelDeadzone = clamp(Profile::getInt(
			"Mouse", "MouseWheelDeadzone", 25), 0, 100) / 100.0;
		mouseWheelRange = clamp(Profile::getInt(
			"Mouse", "MouseWheelSaturation", 100),
				mouseWheelDeadzone, 100) / 100.0;
		mouseWheelRange = max(0.0, mouseWheelRange - mouseWheelDeadzone);
		mouseWheelSpeed = Profile::getInt(
			"Mouse", "MouseWheelSpeed", 255);
		mouseWheelJumpDelayTimePerStep = max(0, Profile::getInt(
			"Mouse", "WheelJumpDelayTimePerStep", 1));
		moveDeadzone = clamp(Profile::getInt(
			"Gamepad", "MoveCharacterThreshold", 50), 0, 100) / 100.0;
		moveStraightBias = clamp(Profile::getInt(
			"Gamepad", "MoveStraightBias", 50), 0, 100) / 100.0;
		cancelAutoRunDeadzone = clamp(int(Profile::getInt(
			"Gamepad", "CancelAutoRunThreshold", 80) / 100.0 * 255.0), 0, 255);
		mouseLookIdleResetTime = Profile::getInt(
			"Mouse", "CameraIdleResetTime");
		bool mouseLookVerifyCenterCursor = Profile::getBool(
			"Mouse", "CameraVerifyCenteredCursor");
		bool mouseLookVerifyOriginCursor = Profile::getBool(
			"Mouse", "CameraVerifyOriginCursor");
		mouseLookResetOnChatBox = Profile::getBool(
			"Mouse", "CameraRestartWhenUseChatBox");
		mouseLookQuickTurnToLook = Profile::getInt(
			"Mouse", "CameraQuickSwapTurnToLook");
		mouseLookQuickLookToTurn = Profile::getInt(
			"Mouse", "CameraQuickSwapLookToTurn");
		mouseLookStartThrottleDistance = Profile::getInt(
			"Mouse", "LookStartThrottleDistance");
		mouseTurnStartThrottleDistance = Profile::getInt(
			"Mouse", "TurnStartThrottleDistance");
		mouseLookThrottleSteps = Profile::getInt(
			"Mouse", "MouseLookThrottleSteps");
		if( mouseLookThrottleSteps <= 0 )
			mouseLookThrottleSteps = 7;

		lookStartStyle =
			mouseLookVerifyCenterCursor && !mouseLookVerifyOriginCursor
				? mouseLookStartThrottleDistance > 0
					? eMouseLookStartStyle_MoveThenJumpToCenter
					: eMouseLookStartStyle_ImmediateJumpToCenter
				: mouseLookVerifyOriginCursor && !mouseLookVerifyCenterCursor
					? mouseLookStartThrottleDistance > 0
						? eMouseLookStartStyle_MoveThenJumpToOrigin
						: eMouseLookStartStyle_ImmediateLockToOrigin
					: eMouseLookStartStyle_ContinuousMotion;
		turnStartStyle =
			mouseLookVerifyCenterCursor && !mouseLookVerifyOriginCursor
				? mouseTurnStartThrottleDistance > 0
					? eMouseLookStartStyle_MoveThenJumpToCenter
					: eMouseLookStartStyle_ImmediateJumpToCenter
				: mouseLookVerifyOriginCursor && !mouseLookVerifyCenterCursor
					? mouseTurnStartThrottleDistance > 0
						? eMouseLookStartStyle_MoveThenJumpToOrigin
						: eMouseLookStartStyle_ImmediateLockToOrigin
					: eMouseLookStartStyle_ContinuousMotion;

		std::string aString = Profile::getStr(
			"System", "SafeAsyncKeys");
		if( !aString.empty() )
		{
			std::vector<std::string> aParsedString;
			sanitizeSentence(aString, aParsedString);
			for( size_t i = 0; i < aParsedString.size(); ++i)
			{
				u8 aVKey = dropTo<u8>(keyNameToVirtualKey(aParsedString[i]));
				if( aVKey == 0 )
				{
					logError("Unrecognized key name for safeAsyncKeys: %s",
						aParsedString[i].c_str());
				}
				else if( aVKey == VK_F1 )
				{// Assume all function keys included
					for( aVKey = VK_F1; aVKey <= VK_F24; ++aVKey )
						safeAsyncKeys.push_back(aVKey);
				}
				else if( aVKey == VK_NUMPAD0 || aVKey == VK_NUMPAD1 )
				{// Assume all numpad numbers are included
					for( aVKey = VK_NUMPAD0; aVKey <= VK_NUMPAD9; ++aVKey )
						safeAsyncKeys.push_back(aVKey);
				}
				else if( aVKey == '0' || aVKey == '1' )
				{// Assume all number keys are included
					for( aVKey = '0'; aVKey <= '9'; ++aVKey )
						safeAsyncKeys.push_back(aVKey);
				}
				else
				{
					safeAsyncKeys.push_back(aVKey);
				}
			}
			std::sort(safeAsyncKeys.begin(), safeAsyncKeys.end());
			safeAsyncKeys.erase(
				std::unique(safeAsyncKeys.begin(), safeAsyncKeys.end()),
				safeAsyncKeys.end());
			if( safeAsyncKeys.size() < safeAsyncKeys.capacity() )
			{// Shrink to fit
				std::vector<u8> temp(safeAsyncKeys);
				temp.swap(safeAsyncKeys);
			}
		}
	}
};


//------------------------------------------------------------------------------
// DispatchQueue - auto-capacity-exanding circular buffer
//------------------------------------------------------------------------------

class DispatchQueue
{
public:
	// Initial buffer size must be a power of 2!
	DispatchQueue() :
	  mBuffer(16), mHead(), mTail(), mMouseJumpQueueCount()
	{
	}

	void push_back(const Command& theCommand)
	{
		confirmCanFitOneMore();
		mBuffer[mTail] = DispatchTask();
		mBuffer[mTail].cmd = theCommand;
		mBuffer[mTail].queuedTime = gAppRunTime;

		// Scan command for special details related to queue system
		// Scan only final form of command that TriggerKeyBind will run
		Command aFinalCmd = theCommand;
		while(aFinalCmd.type == eCmdType_TriggerKeyBind)
			aFinalCmd = InputMap::keyBindCommand(aFinalCmd.keyBindID);

		int aCurrJumpHotspotID = 0;
		int aFinalJumpHotspotID = 0;

		switch(aFinalCmd.type)
		{
		case eCmdType_PressAndHoldKey:
		case eCmdType_TapKey:
			if( aFinalCmd.vKey == VK_LBUTTON ||
				aFinalCmd.vKey == VK_MBUTTON ||
				aFinalCmd.vKey == VK_RBUTTON )
			{
				mBuffer[mTail].hasMouseClick = true;
			}
			break;
		case eCmdType_VKeySequence:
			scanVKeySeqForFlags(
				InputMap::cmdVKeySeq(aFinalCmd),
				aCurrJumpHotspotID, aFinalJumpHotspotID,
				mBuffer[mTail].hasMouseJump,
				mBuffer[mTail].hasMouseClick,
				mBuffer[mTail].slow);
			if( aCurrJumpHotspotID )
				aFinalJumpHotspotID = aCurrJumpHotspotID;
			if( mBuffer[mTail].hasMouseJump )
			{
				++mMouseJumpQueueCount;
				if( aFinalJumpHotspotID )
				{// Assign gLastCursorPos now as source point for next jump
					HotspotMap::setLastCursorPos(
						WindowManager::hotspotToOverlayPos(
							HotspotMap::getHotspot(aFinalJumpHotspotID)));
				}
			}
			break;
		case eCmdType_ChatBoxString:
			mBuffer[mTail].slow = true;
			break;
		case eCmdType_MouseClickAtHotspot:
		case eCmdType_RightClickAtHotspot:
		case eCmdType_MouseWheel:
			mBuffer[mTail].hasMouseClick = true;
			// fall through
		case eCmdType_MoveMouseToHotspot:
		case eCmdType_MoveMouseToMenuItem:
		case eCmdType_MoveMouseToOffset:
			mBuffer[mTail].hasMouseJump = true;
			mBuffer[mTail].slow = true;
			++mMouseJumpQueueCount;
			// Assign gLastCursorPos now as source point for next jump
			HotspotMap::setLastCursorPos(aFinalCmd.pos);
			break;
		}
		mTail = (mTail + 1) & dropTo<u32>(mBuffer.size() - 1);
	}


	void push_front(const Command& theCommand)
	{
		// Used for embedded commands inside vkey sequences to temporarily
		// jump them to the front of the queue, so properties set differently
		DBG_ASSERT(!empty());
		confirmCanFitOneMore();
		const bool flagAsSlow = mBuffer[mHead].slow;
		const bool flagAsClicks = mBuffer[mHead].hasMouseClick;
		mHead = (mHead - 1) & dropTo<u32>(mBuffer.size() - 1);
		mBuffer[mHead].cmd = theCommand;
		mBuffer[mHead].progress = 0;
		mBuffer[mHead].queuedTime = 0x7FFFFFFF;
		mBuffer[mHead].hasMouseJump = false;
		mBuffer[mHead].slow = flagAsSlow;
		mBuffer[mHead].hasMouseClick = flagAsClicks;
	}


	void pop_front()
	{
		DBG_ASSERT(!empty());

		if( mBuffer[mHead].hasMouseJump )
			--mMouseJumpQueueCount;
		mHead = (mHead + 1) & dropTo<u32>(mBuffer.size() - 1);
		DBG_ASSERT(!empty() || mMouseJumpQueueCount == 0);
	}


	DispatchTask front()
	{
		DBG_ASSERT(!empty());

		return mBuffer[mHead];
	}


	bool mouseJumpQueued() const
	{
		return mMouseJumpQueueCount > 0;
	}


	bool frontTaskHasMouseClick() const
	{
		if( empty() )
			return false;
		return mBuffer[mHead].hasMouseClick;
	}


	void setCurrTaskProgress(u32 theProgress)
	{
		DBG_ASSERT(!empty());
		mBuffer[mHead].progress = theProgress;
	}


	bool hasFastTaskReady()
	{
		if( empty() )
			return false;

		if( !mBuffer[mHead].slow )
			return true;

		bool foundFastTask = false;
		const u32 aWrapMask = dropTo<u32>(mBuffer.size()) - 1;
		u32 idx = mHead;
		for(; idx != mTail; idx = (idx + 1) & aWrapMask)
		{
			if( !mBuffer[idx].slow )
			{
				foundFastTask = true;
				break;
			}
		}
		if( !foundFastTask )
			return false;

		// Shift tasks between mHead and idx to move fast task to front
		const DispatchTask aFastTask = mBuffer[idx];
		for(;idx != mHead; idx = (idx - 1) & aWrapMask)
			mBuffer[idx] = mBuffer[(idx - 1) & aWrapMask];
		mBuffer[mHead] = aFastTask;

		return true;
	}


	bool hasLongTaskInProgress() const
	{
		if( empty() )
			return false;

		const u32 aWrapMask = dropTo<u32>(mBuffer.size()) - 1;
		u32 idx = mHead;
		for(; idx != mTail; idx = (idx + 1) & aWrapMask)
		{
			if( mBuffer[idx].progress > 0 )
				return true;
		}

		return false;
	}

	bool empty() const
	{
		return mHead == mTail;
	}


private:
	void confirmCanFitOneMore()
	{
		if( ((mTail + 1) & dropTo<u32>(mBuffer.size() - 1)) == mHead )
		{// Adding one means head == tail which would report empty()!
			// Resize by doubling to keep power-of-2 size
			std::vector<DispatchTask> newBuffer(mBuffer.size() * 2);

			for(u32 i = 0, end = dropTo<u32>(mBuffer.size()) - 1; i < end; ++i)
				newBuffer[i] = mBuffer[(mHead + i) & u32(mBuffer.size() - 1)];

			mHead = 0;
			mTail = dropTo<u32>(mBuffer.size() - 1);
			swap(mBuffer, newBuffer);
		}
	}

	static void scanVKeySeqForFlags(
		const u8* theVKeySeq,
		int& theCurrJumpHotspotID,
		int& theFinalJumpHotspotID,
		bool& hasMouseJump,
		bool& hasMouseClick,
		bool& isSlow)
	{
		DBG_ASSERT(theVKeySeq);
		// Hotspots that are clicked on immediately do not count as final
		// destination hotspot since dispatcher will return cursor to previous
		// position in those cases.
		for(const u8* c = theVKeySeq; *c != '\0'; ++c)
		{
			switch(*c)
			{
			case kVKeyMouseJump:
				hasMouseJump = true;
				isSlow = true;
				++c; DBG_ASSERT(*c != '\0');
				theCurrJumpHotspotID = (*c & 0x7F) << 7U;
				++c; DBG_ASSERT(*c != '\0');
				theCurrJumpHotspotID |= (*c & 0x7F);
				break;
			case VK_LBUTTON: case VK_MBUTTON: case VK_RBUTTON:
				hasMouseClick = true;
				// Last hotspot jumped to no longer matters if it is clicked
				theCurrJumpHotspotID = 0;
				break;
			case VK_PAUSE:
				isSlow = true;
				if( theCurrJumpHotspotID )
					theFinalJumpHotspotID = theCurrJumpHotspotID;
				break;
			case kVKeyTriggerKeyBind:
				{
					Command aCmd;
					aCmd.type = eCmdType_TriggerKeyBind;
					++c; DBG_ASSERT(*c != '\0');
					aCmd.keyBindID = u16((*c & 0x7F) << 7U);
					++c; DBG_ASSERT(*c != '\0');
					aCmd.keyBindID |= u16(*c & 0x7F);
					while(aCmd.type == eCmdType_TriggerKeyBind)
						aCmd = InputMap::keyBindCommand(aCmd.keyBindID);
					switch(aCmd.type)
					{
					case eCmdType_TapKey:
						if( aCmd.vKey == VK_LBUTTON ||
							aCmd.vKey == VK_MBUTTON ||
							aCmd.vKey == VK_RBUTTON )
						{
							hasMouseClick = true;
							theCurrJumpHotspotID = 0;
						}
						break;
					case eCmdType_ChatBoxString:
						isSlow = true;
						if( theCurrJumpHotspotID )
							theFinalJumpHotspotID = theCurrJumpHotspotID;
						break;
					case eCmdType_VKeySequence:
						// Use recursion to scan this sequence
						scanVKeySeqForFlags(InputMap::cmdVKeySeq(aCmd),
							theCurrJumpHotspotID, theFinalJumpHotspotID,
							hasMouseJump, hasMouseClick, isSlow);
						break;
					}
				}
				break;
			}
		}
	}

	std::vector<DispatchTask> mBuffer;
	u32 mHead;
	u32 mTail;
	int mMouseJumpQueueCount;
};


//------------------------------------------------------------------------------
// DispatchTracker
//------------------------------------------------------------------------------

struct ZERO_INIT(DispatchTracker)
{
	DispatchQueue queue;
	std::vector<Input> inputs;
	int queuePauseTime;
	int nonModKeyPressAllowedTime;
	int modKeyChangeAllowedTime;
	int chatBoxEndAllowedTime;
	int lastLostFocusTime;
	BitArray<0xFF> keysHeldDown;
	KeysWantDownMap keysWantDown;
	VectorMap<u8, int> keysLockedDown;
	BitArray<eSpecialKey_MoveNum> moveKeysHeld;
	BitArray<eSpecialKey_MoveNum> stickyMoveKeys;
	EOutputMode outputMode;
	EAutoRunMode autoRunMode;
	u16 nextQueuedKey;
	u16 backupQueuedKey;
	bool longTaskInProgress;
	bool typingChatBoxString;
	bool chatBoxActive;
	bool chatBoxWasUsed;
	bool allowFastTasksDuringQueuePause;
	bool manualCharMoveRequested;
	bool manualCharTurnRequested;
	bool manualCharStrafeRequested;
	bool manualMouseMoveRequested;
	bool charMoveForceStopped;
	bool charMoveRequestedThisUpdate;
	bool needSafeMouseTurnToLookTransition;

	POINT mouseJumpDest;
	EMouseMode mouseMode;
	EMouseMode mouseModeExpected;
	EMouseMode mouseModeRequested;
	EMouseMode mouseJumpToMode;
	EMouseLookState mouseLookState;
	int mouseVelX, mouseVelY;
	int mouseLLockTime, mouseRLockTime;
	int mouseLookDragX, mouseLookDragY;
	int mouseDigitalVel;
	int mouseClickAllowedTime;
	int mouseJumpAllowedTime;
	int mouseJumpFinishedTime;
	int mouseLookIdleResetTime;
	int mouseLookPosVerifyTime;
	int mouseLookFailCount;
	int mouseLookThrottleVelCapSq;
	bool mouseJumpRequested;
	bool mouseJumpAttempted;
	bool mouseJumpVerified;
	bool mouseJumpInterpolate;
	bool mouseInterpolateRestart;
	bool mouseInterpolateUpdateDest;
	bool mouseAllowMidJumpControl;
	bool mouseLookNeededToStrafe;
	bool mouseVelLockedThisFrame;

	DispatchTracker() :
		outputMode(eOutputMode_Full),
		autoRunMode(eAutoRunMode_Off),
		mouseMode(eMouseMode_Cursor),
		mouseModeExpected(eMouseMode_Cursor),
		mouseModeRequested(eMouseMode_Cursor),
		mouseJumpToMode(eMouseMode_Cursor)
	{}
};


//------------------------------------------------------------------------------
// Static variables
//------------------------------------------------------------------------------

static Config kConfig;
static DispatchTracker sTracker;


//------------------------------------------------------------------------------
// Debugging
//------------------------------------------------------------------------------

#ifdef INPUT_DISPATCHER_DEBUG_PRINT_SENT_INPUT
#define disDebugPrint(fmt, ...) debugPrint( \
	(strFormat("InputDispatcher: On update %d (%dms): ", \
	gAppUpdateCount, gAppRunTime) + fmt).c_str(), __VA_ARGS__)
#else
#define disDebugPrint(...) ((void)0)
#endif


//------------------------------------------------------------------------------
// Local Functions
//------------------------------------------------------------------------------

static void signalKeyBindUsed(const Command& theCommand, bool recurse = true)
{
	DBG_ASSERT(
		theCommand.type == eCmdType_TriggerKeyBind ||
		theCommand.hasKeybindSignal);
	const int theKeyBindID = theCommand.keyBindID;

	if( recurse )
	{
		const Command& aKeyBindCmd = InputMap::keyBindCommand(theKeyBindID);
		if( aKeyBindCmd.type == eCmdType_TriggerKeyBind )
			signalKeyBindUsed(aKeyBindCmd);
	}

	gFiredSignals.set(InputMap::keyBindSignalID(theKeyBindID));
	switch(theKeyBindID)
	{
	case eSpecialKey_AutoRun:
		sTracker.needSafeMouseTurnToLookTransition = false;
		if( InputMap::keyForSpecialAction(eSpecialKey_AutoRun) )
			sTracker.autoRunMode = eAutoRunMode_Started;
		break;
	case eSpecialKey_MoveF:
	case eSpecialKey_MoveB:
		sTracker.needSafeMouseTurnToLookTransition = false;
		switch(sTracker.autoRunMode)
		{
		case eAutoRunMode_Started:
		case eAutoRunMode_Active:
		case eAutoRunMode_HoldingLockY:
		case eAutoRunMode_HoldingLockXY:
		case eAutoRunMode_LockedY:
		case eAutoRunMode_LockedXY:
			sTracker.autoRunMode = eAutoRunMode_Off;
		}
		break;
	case eSpecialKey_TurnL:
	case eSpecialKey_TurnR:
	case eSpecialKey_StrafeL:
	case eSpecialKey_StrafeR:
		sTracker.needSafeMouseTurnToLookTransition = false;
		switch(sTracker.autoRunMode)
		{
		case eAutoRunMode_HoldingLockX:
		case eAutoRunMode_HoldingLockXY:
		case eAutoRunMode_LockedX:
		case eAutoRunMode_LockedXY:
			sTracker.autoRunMode = eAutoRunMode_Off;
		}
		break;
	}

	// Update the last-used key bind in any key bind cycles if
	// use a key bind directly from outside the cycle
	for(int i = 0, end = InputMap::keyBindCycleCount(); i < end; ++i)
	{
		if( theCommand.fromKeyBindCycle && theCommand.keyBindCycleID == i )
			continue;
		for(int j = 0, end = InputMap::keyBindCycleSize(i); j < end; ++j)
		{
			if( InputMap::keyBindCycleIndexToKeyBindID(i, j) == theKeyBindID )
			{
				if( gKeyBindCycleLastIndex[i] != j )
				{
					gKeyBindCycleLastIndex[i] = j;
					gKeyBindCycleLastIndexChanged.set(i);
				}
				break;
			}
		}
	}
}


static EResult popNextStringChar(const char* theString, int& theTaskProgress)
{
	// Strings should start with '/' or '>'
	DBG_ASSERT(theString && (theString[0] == '/' || theString[0] == '>'));

	// Progress is 1-based - 0 means task hasn't been attempted yet
	theTaskProgress = max(1, theTaskProgress);
	const int idx = theTaskProgress - 1;

	DBG_ASSERT(size_t(idx) <= strlen(theString));

	if( theString[idx] == '\0' )
		return eResult_TaskCompleted;

	++theTaskProgress;
	const u16 kPasteKey = InputMap::keyForSpecialAction(eSpecialKey_PasteText);

	if( theString[idx] == '/' || theString[idx] == '>' )
	{
		if( sTracker.typingChatBoxString )
		{// Let this flag from prev string clear first before starting!
			--theTaskProgress;
			sTracker.queuePauseTime =
				max(sTracker.queuePauseTime, 1);
			sTracker.allowFastTasksDuringQueuePause = true;
			return eResult_Incomplete;
		}

		// Press initial key to switch to chat box mode ('/' or '\r')
		sTracker.nextQueuedKey =
			theString[idx] == '/' ? VK_OEM_2 /*'/' VKey*/ : VK_RETURN;
		// Add a pause to make sure game-side async key checking switches to
		// direct text input in chat box before 'typing' at full speed
		sTracker.queuePauseTime =
			max(sTracker.queuePauseTime,
				kConfig.chatBoxPostFirstKeyDelay);
		sTracker.allowFastTasksDuringQueuePause = false;
		// Flag any movement keys now held down as possibly being "sticky",
		// meaning the game will treat them as continuously held down now,
		// even after the keys are released and even after stop using the
		// chat box (such as in EQ Titanium client)
		sTracker.stickyMoveKeys |= sTracker.moveKeysHeld;
		sTracker.chatBoxActive = true;
		// If can paste, copy the rest of the line into the clipboard now
		if( kPasteKey && OpenClipboard(NULL) )
		{
			std::string aStr(&theString[idx + 1]);
			aStr.resize(aStr.find_first_of("\n\r"));
			const std::wstring& aWStr = widen(aStr);

			EmptyClipboard();
			if( HGLOBAL hGlobUnicode =
					GlobalAlloc(GMEM_MOVEABLE,
					(aWStr.size() + 1) * sizeof(wchar_t)) )
			{
				if( wchar_t* pGlobUnicode =
						(wchar_t*)GlobalLock(hGlobUnicode) )
				{
					memcpy(pGlobUnicode, aWStr.c_str(),
						(aWStr.size() + 1) * sizeof(wchar_t));
					GlobalUnlock(hGlobUnicode);
					SetClipboardData(CF_UNICODETEXT, hGlobUnicode);
				}
			}
			int ansiSize = WideCharToMultiByte(
				CP_ACP, 0, aWStr.c_str(), -1, NULL, 0, NULL, NULL);
			if( HGLOBAL hGlobAnsi =
				GlobalAlloc(GMEM_MOVEABLE, ansiSize) )
			{
				if( char* pGlobAnsi = (char*)GlobalLock(hGlobAnsi) )
				{
					WideCharToMultiByte(CP_ACP, 0, aWStr.c_str(), -1,
						pGlobAnsi, ansiSize, NULL, NULL);
					GlobalUnlock(hGlobAnsi);
					SetClipboardData(CF_TEXT, hGlobAnsi);
				}
			}
			CloseClipboard();

			// Jump progress to the character just before eol char
			theTaskProgress += intSize(aStr.size());
			--theTaskProgress;
		}
	}
	else if( theString[idx] == '\r' )
	{
		// Send the string by pressing carriage return
		sTracker.nextQueuedKey = VK_RETURN;
		// Add delay after press return before allowing any other key presses.
		// This prevents the chat box interface from "absorbing" gameplay-
		// related key presses, which can happen in some games for a time after
		// the carriage return but before the chat box closes out.
		sTracker.queuePauseTime =
			max(sTracker.queuePauseTime,
				kConfig.chatBoxPostEnterDelay);
		sTracker.allowFastTasksDuringQueuePause = false;
	}
	else if( kPasteKey )
	{
		// Paste the string from the clipboard instead of typing it key-by-key
		sTracker.nextQueuedKey = kPasteKey;
		if( !sTracker.typingChatBoxString )
		{
			sTracker.typingChatBoxString = true;
			sTracker.chatBoxWasUsed = true;
		}
	}
	else
	{
		// Queue typing a string character key (possibly w/ shift key modifier)
		// Only printable ASCII characters are supported with this method!
		if( theString[idx] >= ' ' && theString[idx] <= '~' )
			sTracker.nextQueuedKey = TargetApp::typedCharVKey(theString[idx]);
		// Allow releasing shift quickly to continue typing characters
		// when are using chatbox (shouldn't have the same need for a delay
		// as a key sequence since target game likely uses keyboard events
		// instead of direct keyboard polling for chat box typing).
		// This is also checked for "sticky movement keys" while typing.
		if( !sTracker.typingChatBoxString )
		{
			sTracker.typingChatBoxString = true;
			sTracker.chatBoxWasUsed = true;
		}
	}

	return eResult_Incomplete;
}


static EResult popNextKey(const u8* theVKeySequence, int& theTaskProgress)
{
	DBG_ASSERT(sTracker.nextQueuedKey == 0);
	DBG_ASSERT(theTaskProgress >= 0);
	DBG_ASSERT(size_t(theTaskProgress) <= strlen((char*)theVKeySequence));

	while(theVKeySequence[theTaskProgress] != '\0')
	{
		const int idx = theTaskProgress++;
		u8 aVKey = theVKeySequence[idx];

		if( aVKey == kVKeyTriggerKeyBind )
		{
			// Special 3-byte sequence to execute a key bind
			Command aCmd; aCmd.type = eCmdType_TriggerKeyBind;
			u8 c = theVKeySequence[theTaskProgress++];
			DBG_ASSERT(c != '\0');
			aCmd.keyBindID = u16((c & 0x7F) << 7);
			c = theVKeySequence[theTaskProgress++];
			DBG_ASSERT(c != '\0');
			aCmd.keyBindID |= u16(c & 0x7F);
			// Jump this command to the front of the queue, and then
			// return to where we left off here once it is done
			sTracker.queue.setCurrTaskProgress(theTaskProgress);
			sTracker.queue.push_front(aCmd);
			// Make sure own task progress doesn't overwrite temp tasks'
			theTaskProgress = 0;
			return eResult_Incomplete;
		}

		if( aVKey == VK_PAUSE )
		{
			// Special 3-byte sequence to add a forced pause
			u8 c = theVKeySequence[theTaskProgress++];
			DBG_ASSERT(c != '\0');
			int aDelay = (c & 0x7F) << 7;
			c = theVKeySequence[theTaskProgress++];
			DBG_ASSERT(c != '\0');
			aDelay |= (c & 0x7F);
			// Delays at end of sequence are ignored
			if( theVKeySequence[theTaskProgress] == '\0' )
				return eResult_TaskCompleted;
			sTracker.queuePauseTime = MAX(sTracker.queuePauseTime, aDelay);
			sTracker.allowFastTasksDuringQueuePause = true;
			return eResult_Incomplete;
		}

		if( aVKey == kVKeyMouseJump )
		{
			// Special 3-byte sequence to cause mouse cursor jump to hotspot
			u8 c = theVKeySequence[theTaskProgress++];
			DBG_ASSERT(c != '\0');
			int aHotspotID = (c & 0x7F) << 7;
			c = theVKeySequence[theTaskProgress++];
			DBG_ASSERT(c != '\0');
			aHotspotID |= (c & 0x7F);
			sTracker.mouseJumpDest = WindowManager::hotspotToOverlayPos(
				HotspotMap::getHotspot(aHotspotID));
			sTracker.mouseJumpRequested = true;
			sTracker.mouseJumpInterpolate = false;
			sTracker.mouseAllowMidJumpControl = false;
			sTracker.mouseJumpToMode = eMouseMode_PostJump;
			continue;
		}

		if( aVKey == kVKeyForceRelease )
		{
			// Flag next key should be released instead of pressed
			// Just set the flags since this can never be an actual key
			sTracker.nextQueuedKey |= kVKeyForceReleaseFlag;
		}
		else if( sTracker.nextQueuedKey & kVKeyMask )
		{
			// Has a key assigned - must be a modifier key, so
			// first convert it to a flag value instead
			switch(sTracker.nextQueuedKey & kVKeyMask)
			{
			case VK_SHIFT:
				sTracker.nextQueuedKey |= kVKeyShiftFlag;
				break;
			case VK_CONTROL:
				sTracker.nextQueuedKey |= kVKeyCtrlFlag;
				break;
			case VK_MENU:
				sTracker.nextQueuedKey |= kVKeyAltFlag;
				break;
			case VK_LWIN:
				sTracker.nextQueuedKey |= kVKeyWinFlag;
				break;
			default:
				// Should have exited aleady if it wasn't a modifier key!
				DBG_ASSERT(false);
			}
			sTracker.nextQueuedKey &= ~kVKeyMask;
			// Now add the actual key
			sTracker.nextQueuedKey |= aVKey;
		}
		else
		{
			// Add the key while maintaining flags.
			// If this is a modifier key and is not the last one,
			// the next value will convert this key to a flag instead.
			sTracker.nextQueuedKey |= aVKey;
		}
		// Check if reached a non-modifier key to press
		if( (sTracker.nextQueuedKey & kVKeyMask) != 0 &&
			(sTracker.nextQueuedKey & kVKeyMask) != VK_SHIFT &&
			(sTracker.nextQueuedKey & kVKeyMask) != VK_CONTROL &&
			(sTracker.nextQueuedKey & kVKeyMask) != VK_MENU &&
			(sTracker.nextQueuedKey & kVKeyMask) != VK_LWIN )
		{
			// Done for now
			break;
		}
	}

	if( theVKeySequence[theTaskProgress] == '\0' )
	{
		// Set a flags-only key to just be 0
		if( sTracker.nextQueuedKey && !(sTracker.nextQueuedKey & kVKeyMask) )
			sTracker.nextQueuedKey = 0;
		return eResult_TaskCompleted;
	}

	return eResult_Incomplete;
}


static bool isMouseButton(int theVKey)
{
	switch(theVKey & kVKeyMask)
	{
	case VK_LBUTTON:
	case VK_MBUTTON:
	case VK_RBUTTON:
		return true;
	}
	return false;
}


static bool isModKey(int theBaseVKey)
{
	DBG_ASSERT(!(theBaseVKey & ~kVKeyMask));
	switch(theBaseVKey)
	{
	case VK_SHIFT:
	case VK_CONTROL:
	case VK_MENU:
	case VK_LWIN:
		return true;
	}
	return false;
}


static int modKeysHeldAsFlags()
{
	int result = 0;
	if( sTracker.keysHeldDown.test(VK_SHIFT) )
		result |= kVKeyShiftFlag;
	if( sTracker.keysHeldDown.test(VK_CONTROL) )
		result |= kVKeyCtrlFlag;
	if( sTracker.keysHeldDown.test(VK_MENU) )
		result |= kVKeyAltFlag;
	if( sTracker.keysHeldDown.test(VK_LWIN) )
		result |= kVKeyWinFlag;

	return result;
}


static bool outputModeAllowsKeyPress(int theVKey)
{
	if( sTracker.outputMode == eOutputMode_MouseOnly &&
		!isMouseButton(theVKey) &&
		!(theVKey & kVKeyWinFlag) )
	{
		return false;
	}

	return true;
}


static bool requiredModKeysAreAlreadyHeld(int theVKey)
{
	return
		(theVKey & kVKeyModsMask) == modKeysHeldAsFlags();
}


static bool isSafeAsyncKey(int theVKey)
{
	// These are keys that can be pressed while typing in a macro into the
	// chat box, without interfering with the typing, and with the given key
	// still having its intended in-game effect even while the chat box is
	// being actively typed into.
	if( kConfig.safeAsyncKeys.empty() )
		return false;

	// Only keys that don't need modifier keys are safe
	if( (theVKey & ~kVKeyMask) != 0 )
		return false;

	// No keys are safe while already holding a modifier key
	if( modKeysHeldAsFlags() != 0 )
		return false;

	// Mouse buttons are not safe while in certain mouse modes
	if( isMouseButton(theVKey) &&
		(sTracker.mouseMode == eMouseMode_Hide ||
		 sTracker.mouseMode == eMouseMode_PostMoveTo ||
		 sTracker.mouseMode == eMouseMode_PostJump ||
		 sTracker.mouseMode == eMouseMode_JumpClicked ||
		 sTracker.queue.mouseJumpQueued() ||
		 sTracker.mouseJumpRequested) )
		return false;

	// Which are safe async keys depend on the game, so use Profile data
	return
		std::binary_search(
			kConfig.safeAsyncKeys.begin(),
			kConfig.safeAsyncKeys.end(),
			theVKey & kVKeyMask);
}


static bool hiddenCursorMode(EMouseMode theMode)
{
	switch(theMode)
	{
	case eMouseMode_LookTurn:
	case eMouseMode_LookOnly:
	case eMouseMode_LookAuto:
	case eMouseMode_Hide:
	case eMouseMode_SwapToTurn:
	case eMouseMode_SwapToLook:
	case eMouseMode_LookReady:
		return true;
	}

	return false;
}


static inline void setCurrentMouseMode(EMouseMode theMouseMode)
{
	#ifdef INPUT_DISPATCHER_DEBUG_PRINT_SENT_INPUT
	// Report actual switches between major mouse modes (mouse look vs cursor)
	EMouseMode oldMouseMode = sTracker.mouseMode;
	EMouseMode newMouseMode = theMouseMode;
	switch(oldMouseMode)
	{
	case eMouseMode_Default:
	case eMouseMode_PostMoveTo:
	case eMouseMode_PostJump:
	case eMouseMode_JumpClicked:
		oldMouseMode = eMouseMode_Cursor;
		break;
	}
	switch(newMouseMode)
	{
	case eMouseMode_Default:
	case eMouseMode_PostMoveTo:
	case eMouseMode_PostJump:
	case eMouseMode_JumpClicked:
		newMouseMode = eMouseMode_Cursor;
		break;
	case eMouseMode_Cursor:
	case eMouseMode_LookTurn:
	case eMouseMode_LookOnly:
	case eMouseMode_LookReady:
	case eMouseMode_Hide:
		// Valid for sTracer.mouseMode
		break;
	default:
		// Other values are for .expected or .requested but not just .mouseMode!
		DBG_ASSERT(false && "Not valid value for sTracker.mouseMode!");
	}
	if( newMouseMode != oldMouseMode )
	{
		switch(newMouseMode)
		{
		case eMouseMode_Cursor:
			disDebugPrint("Starting Cursor Mode\n");
			break;
		case eMouseMode_LookTurn:
			disDebugPrint("Starting RMB (look+turn) ML Mode\n");
			break;
		case eMouseMode_LookOnly:
			disDebugPrint("Starting LMB (look only) ML Mode\n");
			break;
		case eMouseMode_LookReady:
			disDebugPrint("Starting Mouse Look Ready mode\n");
			break;
		case eMouseMode_Hide:
			disDebugPrint("Starting Hide Cursor Mode\n");
			break;
		}
	}
	#endif
	
	sTracker.mouseMode = theMouseMode;
}


static void offsetMousePos()
{
	int aMouseLookDragDistSq = 0;
	const bool holdingLMB = sTracker.keysHeldDown.test(VK_LBUTTON);
	const bool holdingRMB = sTracker.keysHeldDown.test(VK_RBUTTON);
	const bool mouseLookDragging =
		(sTracker.mouseMode == eMouseMode_LookTurn && holdingRMB) ||
		(sTracker.mouseMode == eMouseMode_LookOnly && holdingLMB);
	if( mouseLookDragging &&
		(sTracker.mouseLLockTime ||
		 sTracker.mouseRLockTime ||
		 sTracker.mouseLookState == eMouseLookState_Throttle) )
	{// Need to calculate how far have moved from Mouse Look start point
		aMouseLookDragDistSq =
			(sTracker.mouseLookDragX * sTracker.mouseLookDragX) +
			(sTracker.mouseLookDragY * sTracker.mouseLookDragY);
		// Allow LMB/RMB to be let up early if dragged mouse enough since
		// started Mouse Look and first held the button, and thus won't
		// register as just a straight mouse click any more but a "drag".
		// Other locks may still prevent button from being released though.
		if( aMouseLookDragDistSq >= kMouseMaxClickMoveDistSq )
			sTracker.mouseLLockTime = sTracker.mouseRLockTime = 0;
		// 0 value not only releases the lock but acts as a flag in other
		// code that the lock was specifically released due to drag distance
	}

	if( sTracker.mouseVelLockedThisFrame )
	{
		sTracker.mouseVelLockedThisFrame = false;
		return;
	}

	if( sTracker.charMoveForceStopped )
	{
		// RMB + horizontal mouse motion = turning = abort when force stopped
		if( sTracker.keysHeldDown.test(VK_RBUTTON) &&
			sTracker.mouseVelX != 0 )
		{
			sTracker.charMoveRequestedThisUpdate = true;
			sTracker.mouseVelX = 0;
		}
	}

	if( !sTracker.mouseVelX && !sTracker.mouseVelY )
		return;

	if( sTracker.mouseJumpRequested )
	{
		if( !sTracker.mouseJumpInterpolate )
			return;

		if( !sTracker.mouseAllowMidJumpControl )
		{
			if( sTracker.mouseJumpAttempted )
				return;
			sTracker.mouseVelX = sTracker.mouseVelY = 0;
			return;
		}

		if( !sTracker.mouseJumpVerified )
		{// Influence destination pos rather than applying vel directly
			const bool jumpingToCursorPos =
				sTracker.mouseJumpDest.x == gLastCursorPos.x &&
				sTracker.mouseJumpDest.y == gLastCursorPos.y;
			sTracker.mouseJumpDest.x += sTracker.mouseVelX;
			sTracker.mouseJumpDest.y += sTracker.mouseVelY;
			sTracker.mouseJumpDest =
				WindowManager::overlayPosValidated(sTracker.mouseJumpDest);
			if( jumpingToCursorPos )
				HotspotMap::setLastCursorPos(sTracker.mouseJumpDest);
			sTracker.mouseVelX = sTracker.mouseVelY = 0;
			sTracker.mouseInterpolateUpdateDest = true;
			return;
		}
	}

	// Whether movement is allowed depends on mode
	switch(sTracker.mouseMode)
	{
	case eMouseMode_Cursor:
		// Always allow
		sTracker.mouseLookState = eMouseLookState_Off;
		break;
	case eMouseMode_LookTurn:
		// Allow once right mouse button is held down
		if( !holdingRMB )
			return;
		break;
	case eMouseMode_LookOnly:
		// Allow once left mouse button is held down
		if( !holdingLMB )
			return;
		break;
	default:
		// Never allow
		sTracker.mouseVelX = sTracker.mouseVelY = 0;
		return;
	}

	int anAppliedX = sTracker.mouseVelX;
	int anAppliedY = sTracker.mouseVelY;

	const int aRequestedVelMagSq =
		(sTracker.mouseVelX * sTracker.mouseVelX) +
		(sTracker.mouseVelY * sTracker.mouseVelY);

	// Ease out prior cap over time for smoother transition to unrestricted
	if( sTracker.mouseLookThrottleVelCapSq > 0 )
	{
		sTracker.mouseLookThrottleVelCapSq +=
			max(1, sTracker.mouseLookThrottleVelCapSq / 2);
	}

	switch(sTracker.mouseLookState)
	{
	case eMouseLookState_Off:
		// Cancel prior cap immediately
		sTracker.mouseLookThrottleVelCapSq = 0;
		break;
	case eMouseLookState_Throttle:
		// Set velocity cap according to distance-based startup throttling
		{
			const int kClampDist =
				sTracker.mouseMode == eMouseMode_LookTurn
					? kConfig.mouseTurnStartThrottleDistance :
				sTracker.mouseMode == eMouseMode_LookOnly
					? kConfig.mouseLookStartThrottleDistance : 0;
			if( aMouseLookDragDistSq < kClampDist * kClampDist )
			{
				sTracker.mouseLookState = eMouseLookState_Throttle;
				const int kVelCap =  
					max(1, kClampDist / kConfig.mouseLookThrottleSteps);
				const int aCurrDist = int(sqrt(double(aMouseLookDragDistSq)));
				const int aDistLeft = kClampDist - aCurrDist;
				// The math below is a linear velocity cap (kVelCap per frame)
				// if the request is consistently >= kVelCap from the start and
				// should end right at kClampDist in this common/ideal case.
				// However, if slower movement is used initially and then sped
				// up, position can end up at a partial step, and end up at the
				// end overshooting the outer boundary and increasing the odds
				// of ending with the cursor over a UI element before the game
				// kicks in to Mouse Look mode. To counter this, it averages
				// a "full step every time then clamp" strategy with a "slide
				// to the next boundary" strategy that halves that worst-case
				// overshoot at the cost of a small spread-out speed ripple,
				// but importantly without ever producing a frame that is
				// significantly less motion than the previous (a "hitch")
				// that would occur if used either strategy alone.
				int aMaxAddedDist = aDistLeft % kVelCap;
				// If at exact step use a full step rather than 0
				if( !aMaxAddedDist ) aMaxAddedDist = kVelCap;
				aMaxAddedDist = (aMaxAddedDist + kVelCap) / 2;
				// Set the cap for this frame
				sTracker.mouseLookThrottleVelCapSq =
					max(1, aMaxAddedDist * aMaxAddedDist);
			}
			else
			{
				sTracker.mouseLookState = eMouseLookState_Verify;
			}
		}
		break;
	case eMouseLookState_WaitForGameJump:
		// Don't apply any motion until checkMouseLookRestore() changes this
		return;
	case eMouseLookState_Verify:
		// Apply motion normally and wait for checkMouseLookRestore() update
		break;
	case eMouseLookState_Stable:
		// Continue to apply motion normally (w/ cap ease-off)
		break;
	default:
		DBG_ASSERT(false);
		break;
	}

	// Don't apply cap (now or in future) once requesting less than it
	if( aRequestedVelMagSq <= sTracker.mouseLookThrottleVelCapSq )
		sTracker.mouseLookThrottleVelCapSq = 0;

	if( sTracker.mouseLookThrottleVelCapSq )
	{
		// Cap magnitude of velocity requested while maintaining direction
		const double aCappedVelMag =
			sqrt(double(sTracker.mouseLookThrottleVelCapSq));
		const double aRequestedVelMag = sqrt(double(aRequestedVelMagSq));
		const double aCappedVelX =
			sTracker.mouseVelX * aCappedVelMag / aRequestedVelMag;
		const double aCappedVelY =
			sTracker.mouseVelY * aCappedVelMag / aRequestedVelMag;
		// Deal with double->int rounding
		anAppliedX = aCappedVelX < 0 ?
			int(aCappedVelX - 0.5) : int(aCappedVelX + 0.5);
		anAppliedY = aCappedVelY < 0 ?
			int(aCappedVelY - 0.5) : int(aCappedVelY + 0.5);
		const int anAppliedVelMagSq =
			(anAppliedX * anAppliedX + anAppliedY * anAppliedY);
		if( anAppliedVelMagSq > sTracker.mouseLookThrottleVelCapSq + 1 )
		{
			if( abs(anAppliedX) > abs(anAppliedY) )
				anAppliedX -= anAppliedX > 0 ? 1 : -1;
			else
				anAppliedY -= anAppliedY > 0 ? 1 : -1;
		}
		// Make sure have a minimum of 1 mickey of movement
		if( anAppliedX == 0 && anAppliedY == 0 )
		{
			anAppliedX = abs(sTracker.mouseVelX) >= abs(sTracker.mouseVelY)
				? (sTracker.mouseVelX < 0 ? -1 : 1) : 0;
			anAppliedY = abs(sTracker.mouseVelY) >= abs(sTracker.mouseVelX)
				? (sTracker.mouseVelY < 0 ? -1 : 1) : 0;
		}
	}

	// Track total drag delta when holding a mouse button for mouse look mode
	if( mouseLookDragging )
	{
		sTracker.mouseLookDragX += anAppliedX;
		sTracker.mouseLookDragY += anAppliedY;
	}

	Input anInput;
	anInput.type = INPUT_MOUSE;
	anInput.mi.dx = anAppliedX;
	anInput.mi.dy = anAppliedY;
	anInput.mi.dwFlags = MOUSEEVENTF_MOVE;
	sTracker.inputs.push_back(anInput);

	// Subtract out whatever was actually applied and keep the rest for later
	sTracker.mouseVelX -= anAppliedX;
	sTracker.mouseVelY -= anAppliedY;
}


static void jumpMouseToPos(POINT theDestPos)
{
	// No jumps allowed while holding down a mouse button!
	DBG_ASSERT(!sTracker.keysHeldDown.test(VK_LBUTTON));
	DBG_ASSERT(!sTracker.keysHeldDown.test(VK_MBUTTON));
	DBG_ASSERT(!sTracker.keysHeldDown.test(VK_RBUTTON));

	if( sTracker.mouseJumpAttempted && sTracker.mouseJumpVerified )
		return;

	sTracker.mouseJumpAttempted = true;
	sTracker.mouseJumpVerified = false;

	// If already at dest pos anyway, don't bother with the jump itself
	const POINT& aCurrentPos = WindowManager::mouseToOverlayPos();
	if( aCurrentPos.x == theDestPos.x && aCurrentPos.y == theDestPos.y )
	{
		sTracker.mouseJumpVerified = true;
		return;
	}

	sTracker.mouseJumpFinishedTime = gAppRunTime + kConfig.mouseJumpDelayTime;
	theDestPos = WindowManager::overlayPosToNormalizedMousePos(theDestPos);
	Input anInput;
	anInput.type = INPUT_MOUSE;
	anInput.mi.dx = theDestPos.x;
	anInput.mi.dy = theDestPos.y;
	anInput.mi.dwFlags = MOUSEEVENTF_MOVEABSOLUTE;
	sTracker.inputs.push_back(anInput);
}


static bool verifyCursorJumpedTo(const POINT& theDestPos)
{
	if( !sTracker.mouseJumpAttempted )
		return false;

	// If skipping all output always act as if jump was successful
	if( sTracker.outputMode == eOutputMode_None )
		sTracker.mouseJumpVerified = true;

	if( !sTracker.mouseJumpVerified )
	{
		static int sFailedJumpAttemptsInARow = 0;
		const POINT& aCurrentPos = WindowManager::mouseToOverlayPos();
		if( abs(aCurrentPos.x - theDestPos.x) >= 2 ||
			abs(aCurrentPos.y - theDestPos.y) >= 2 )
		{
			const bool retryJump = ++sFailedJumpAttemptsInARow < 5;
			disDebugPrint(
				"Cursor jump to %d x %d failed! %s\n",
				theDestPos.x, theDestPos.y,
				retryJump ? "Will attempt jump again" : "Giving up!");
			if( retryJump )
				return false;
		}
		sFailedJumpAttemptsInARow = 0;
	}

	// If reached this point, jump was attempted and verified successful
	// Now just need to wait minimum post-jump time
	sTracker.mouseJumpVerified = true;
	if( gAppRunTime < sTracker.mouseJumpFinishedTime )
		return false;

	// Jump process completed! Clear flags for next jump attempt
	sTracker.mouseJumpAttempted = false;
	sTracker.mouseJumpVerified = false;
	sTracker.mouseJumpInterpolate = false;
	sTracker.mouseAllowMidJumpControl = false;

	// Reached jump destination and can update mouse mode accordingly
	setCurrentMouseMode(sTracker.mouseJumpToMode);
	return true;
}


static void trailMouseToPos(const POINT& theDestPos)
{
	if( sTracker.outputMode == eOutputMode_None )
	{
		sTracker.mouseJumpAttempted = true;
		sTracker.mouseJumpVerified = true;
		return;
	}

	if( sTracker.mouseJumpAttempted && sTracker.mouseJumpVerified )
		return;

	static int sStartTime = 0, sTrailTime = 0;
	static int sStartPosX, sStartPosY, sTrailDistX, sTrailDistY;

	if( sTracker.mouseInterpolateRestart )
	{
		sStartTime = gAppRunTime - gAppFrameTime;
		sTracker.mouseInterpolateUpdateDest = true;
	}

	if( sTracker.mouseInterpolateUpdateDest )
	{
		const POINT& aCurrPos = WindowManager::mouseToOverlayPos();
		if( aCurrPos.x == theDestPos.x && aCurrPos.y == theDestPos.y )
		{// Already at destination - treat as verified jump
			sTracker.mouseJumpAttempted = true;
			sTracker.mouseJumpVerified = true;
			sTracker.mouseInterpolateRestart = false;
			return;
		}
		sStartPosX = aCurrPos.x; sStartPosY = aCurrPos.y;
		sTrailDistX = theDestPos.x - aCurrPos.x;
		sTrailDistY = theDestPos.y - aCurrPos.y;
		sTracker.mouseInterpolateUpdateDest = false;
	}

	if( sTracker.mouseInterpolateRestart )
	{
		const int kMinTrailTime = 100;
		const int kMaxTrailTime =
			max(kMinTrailTime, int(300 / HotspotMap::getJumpDistMult()));
		const int aDistance = int(sqrt(
			double(sTrailDistX) * sTrailDistX +
			double(sTrailDistY) * sTrailDistY));
		sTrailTime = clamp(aDistance, kMinTrailTime, kMaxTrailTime);
		sTracker.mouseInterpolateRestart = false;
	}

	POINT aNewPos = { sStartPosX, sStartPosY };
	const int aTrailTimePassed = gAppRunTime - sStartTime;
	if( aTrailTimePassed >= sTrailTime )
	{
		aNewPos.x += sTrailDistX;
		aNewPos.y += sTrailDistY;
	}
	else
	{
		double anInterpTime = 1.0 - (double(aTrailTimePassed) / sTrailTime);
		anInterpTime = 1.0 - (anInterpTime * anInterpTime);
		aNewPos.x += LONG(sTrailDistX * anInterpTime);
		aNewPos.y += LONG(sTrailDistY * anInterpTime);
	}

	if( aNewPos.x == sStartPosX + sTrailDistX &&
		aNewPos.y == sStartPosY + sTrailDistY )
	{// Should end up at destination - flag as attempted jump
		sTracker.mouseJumpAttempted = true;
		sTracker.mouseJumpVerified = false;
	}

	sTracker.mouseJumpFinishedTime = gAppRunTime + kConfig.mouseJumpDelayTime;
	aNewPos = WindowManager::overlayPosToNormalizedMousePos(aNewPos);
	Input anInput;
	anInput.type = INPUT_MOUSE;
	anInput.mi.dx = aNewPos.x;
	anInput.mi.dy = aNewPos.y;
	anInput.mi.dwFlags = MOUSEEVENTF_MOVEABSOLUTE;
	sTracker.inputs.push_back(anInput);
}


static void queueMoveMouseTo(const Command& theCommand)
{
	Command aCmd;
	aCmd.type = theCommand.type;
	if( theCommand.andRClick )
		aCmd.type = eCmdType_RightClickAtHotspot;
	else if( theCommand.andLClick )
		aCmd.type = eCmdType_MouseClickAtHotspot;

	switch(theCommand.type)
	{
	case eCmdType_MoveMouseToHotspot:
	case eCmdType_MouseClickAtHotspot:
	case eCmdType_RightClickAtHotspot:
		aCmd.pos = WindowManager::hotspotToOverlayPos(
			HotspotMap::getHotspot(theCommand.hotspotID));
		break;
	case eCmdType_MoveMouseToMenuItem:
		gHotspotsGuideMode = eHotspotGuideMode_Disabled;
		aCmd.pos = WindowManager::menuItemMousePos(
			theCommand.rootMenuID, theCommand.menuItemID);
		break;
	case eCmdType_HotspotSelect:
		if( !sTracker.queue.mouseJumpQueued() &&
			!sTracker.mouseJumpRequested &&
			sTracker.mouseModeRequested == eMouseMode_Cursor &&
			sTracker.mouseMode == eMouseMode_Cursor &&
			sTracker.outputMode != eOutputMode_None )
		{
			// May not have been tracking mouse cursor despite being in
			// cursor mode if also performing a mouse drag, since in some
			// games holding a mouse button may jump the cursor to center-
			// screen to prepare for mouse look and we have no way of
			// knowing if it was that or a click-and-drag on UI. It is thus
			// assumed to be the latter if requesting a hotspot select, so
			// to be accurate need to update mouse pos for HotspotMap.
			HotspotMap::setLastCursorPos(WindowManager::mouseToOverlayPos());
		}
		if( const int aNextHotspot =
				HotspotMap::getNextHotspotInDir(ECommandDir(theCommand.dir)) )
		{
			aCmd.type = eCmdType_MoveMouseToHotspot;
			aCmd.pos = WindowManager::hotspotToOverlayPos(
				HotspotMap::getHotspot(aNextHotspot));
			break;
		}
		aCmd.type = eCmdType_MoveMouseToOffset;
		// fall through
	case eCmdType_MoveMouseToOffset:
		aCmd.pos = gLastCursorPos;
		switch(theCommand.dir)
		{
		case eCmd8Dir_L:
		case eCmd8Dir_UL:
		case eCmd8Dir_DL:
			aCmd.pos.x -= HotspotMap::getBaseJumpDist();
			break;
		case eCmd8Dir_R:
		case eCmd8Dir_UR:
		case eCmd8Dir_DR:
			aCmd.pos.x += HotspotMap::getBaseJumpDist();
			break;
		}
		switch(theCommand.dir)
		{
		case eCmd8Dir_U:
		case eCmd8Dir_UL:
		case eCmd8Dir_UR:
			aCmd.pos.y -= HotspotMap::getBaseJumpDist();
			break;
		case eCmd8Dir_D:
		case eCmd8Dir_DL:
		case eCmd8Dir_DR:
			aCmd.pos.y += HotspotMap::getBaseJumpDist();
			break;
		}
		aCmd.pos = WindowManager::overlayPosValidated(aCmd.pos);
		break;
	default:
		DBG_ASSERT(false && "Invalid command type for queueMoveMouseTo()!");
		return;
	}

	sTracker.queue.push_back(aCmd);
}


static void lockKeyDownFor(int theBaseVKey, int theLockTime)
{
	DBG_ASSERT(!(theBaseVKey & ~kVKeyMask));
	int& aLockEndTime = sTracker.keysLockedDown.findOrAdd(u8(theBaseVKey), 0);
	aLockEndTime = max(aLockEndTime, gAppRunTime + theLockTime);
}


static int keyLockDownRemainingTime(int theBaseVKey)
{
	int result = 0;
	VectorMap<u8, int>::iterator itr =
		sTracker.keysLockedDown.find(dropTo<u8>(theBaseVKey));
	if( itr != sTracker.keysLockedDown.end() )
	{
		if( gAppRunTime < itr->second )
			result = itr->second - gAppRunTime;
		else
			sTracker.keysLockedDown.erase(itr);
	}
	if( theBaseVKey == VK_LBUTTON )
		result = max(result, sTracker.mouseLLockTime - gAppRunTime);
	else if( theBaseVKey == VK_RBUTTON )
		result = max(result, sTracker.mouseRLockTime - gAppRunTime);
	return result;
}


static EResult setKeyDown(int theKey, bool down)
{
	// No flags should be set on key (break combo keys into individual keys!)
	DBG_ASSERT(!(theKey & ~kVKeyMask));

	if( theKey == 0 )
		return eResult_InvalidParameter;

	const bool wasDown = sTracker.keysHeldDown.test(theKey);
	if( down == wasDown )
		return eResult_Ok;

	// May not be allowed to press non-mod keys yet
	if( down && !sTracker.typingChatBoxString &&
		!isModKey(theKey) &&
		gAppRunTime < sTracker.nonModKeyPressAllowedTime )
	{
		return eResult_NotAllowed;
	}

	// May not be allowed to press or release any mod keys yet
	if( isModKey(theKey) && !sTracker.typingChatBoxString &&
		gAppRunTime < sTracker.modKeyChangeAllowedTime )
	{ return eResult_NotAllowed; }

	// May not be allowed to click or release a mouse button yet
	if( isMouseButton(theKey) )
	{
		if( down &&
			(sTracker.mouseJumpRequested ||
			 gAppRunTime < sTracker.mouseClickAllowedTime) )
		{ return eResult_NotAllowed; }

		if( down && sTracker.charMoveForceStopped )
		{
			// Don't let both buttons be down at once which can cause movement
			if( theKey == VK_LBUTTON && sTracker.keysHeldDown.test(VK_RBUTTON) )
				return eResult_NotAllowed;
			if( theKey == VK_RBUTTON && sTracker.keysHeldDown.test(VK_LBUTTON) )
				return eResult_NotAllowed;
		}
	}

	// May not be allowed to release the given key yet
	if( !down && keyLockDownRemainingTime(theKey) > 0 )
 		return eResult_NotAllowed;

	Input anInput;
	int aLockDownTime = kConfig.baseKeyReleaseLockTime;
	switch(theKey)
	{
	case kVKeyModKeyOnlyBase:
		// Just a dummy base key used when want to press a mod key by itself
		// Don't actually press it, but act like did
		sTracker.keysHeldDown.set(theKey, down);
		return eResult_Ok;
	case VK_LBUTTON:
		anInput.type = INPUT_MOUSE;
		anInput.mi.dwFlags = down
			? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP;
		aLockDownTime = kConfig.mouseClickLockTime;
		break;
	case VK_RBUTTON:
		anInput.type = INPUT_MOUSE;
		anInput.mi.dwFlags = down
			? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_RIGHTUP;
		aLockDownTime = kConfig.mouseClickLockTime;
		break;
	case VK_MBUTTON:
		anInput.type = INPUT_MOUSE;
		anInput.mi.dwFlags = down
			? MOUSEEVENTF_MIDDLEDOWN : MOUSEEVENTF_MIDDLEUP;
		aLockDownTime = kConfig.mouseClickLockTime;
		break;
	case VK_SHIFT:
	case VK_CONTROL:
	case VK_MENU:
	case VK_LWIN:
		if( !sTracker.typingChatBoxString )
		{
			aLockDownTime = kConfig.minModKeyChangeTime;
			sTracker.nonModKeyPressAllowedTime =
				gAppRunTime + kConfig.minModKeyChangeTime;
		}
		// fall through
	default:
		anInput.type = INPUT_KEYBOARD;
		anInput.ki.wVk = dropTo<WORD>(theKey);
		anInput.ki.dwFlags = down ? 0 : KEYEVENTF_KEYUP;
		break;
	}

	sTracker.inputs.push_back(anInput);
	sTracker.keysHeldDown.set(theKey, down);
	if( down )
	{
		lockKeyDownFor(theKey, aLockDownTime);
		if( !isModKey(theKey) && !sTracker.typingChatBoxString )
		{
			sTracker.modKeyChangeAllowedTime =
				gAppRunTime + kConfig.minModKeyChangeTime;
		}
	}

	if( anInput.type == INPUT_MOUSE )
	{
		if( !down )
		{
			// Lock cursor jump and mod key changes after release a mouse
			// button, as well as re-clicking a mouse button immediately after.
			// Mouse buttons are special because the "click" of a mouse is
			// often on release, unlike a keyboard keys that "click" on initial
			// press, which is why the release time matters for them
			sTracker.mouseJumpAllowedTime =
				gAppRunTime + kConfig.mouseJumpDelayTime;
			sTracker.modKeyChangeAllowedTime =
				gAppRunTime + kConfig.minModKeyChangeTime;
			sTracker.mouseClickAllowedTime =
				gAppRunTime + kConfig.mouseReClickLockTime;
		}
	}

	return eResult_Ok;
}


static bool isManuallyMovingCharacter()
{
	// Only considered moving if pressing a movement direction that is
	// not the same as current auto-run locked axis
	bool result;
	switch(sTracker.autoRunMode)
	{
	case eAutoRunMode_Started:
		result = true;
		break;
	case eAutoRunMode_LockedX:
		result =
			sTracker.moveKeysHeld.test(
				eSpecialKey_MoveF - eSpecialKey_FirstMove) ||
			sTracker.moveKeysHeld.test(
				eSpecialKey_MoveB - eSpecialKey_FirstMove);
		break;
	case eAutoRunMode_LockedY:
		result =
			sTracker.mouseLookNeededToStrafe ||
			sTracker.moveKeysHeld.test(
				eSpecialKey_TurnL - eSpecialKey_FirstMove) ||
			sTracker.moveKeysHeld.test(
				eSpecialKey_TurnR - eSpecialKey_FirstMove) ||
			sTracker.moveKeysHeld.test(
				eSpecialKey_StrafeL - eSpecialKey_FirstMove) ||
			sTracker.moveKeysHeld.test(
				eSpecialKey_StrafeR - eSpecialKey_FirstMove);
		break;
	case eAutoRunMode_LockedXY:
		result = false;
		break;
	default:
		result =
			sTracker.moveKeysHeld.any() ||
			sTracker.mouseLookNeededToStrafe;
		break;
	}

	return result;
}
	

static EMouseMode checkMouseLookModeTransitions()
{
	switch(sTracker.mouseModeExpected)
	{
	case eMouseMode_LookAuto:
	case eMouseMode_SwapToLook:
	case eMouseMode_SwapToTurn:
		// Handled below
		break;
	default:
		// No special handling needed - use exepcted mode
		return sTracker.mouseModeExpected;
	}

	if( sTracker.mouseModeExpected == eMouseMode_LookAuto )
	{
		if( sTracker.moveKeysHeld.any() ||
			sTracker.mouseLookNeededToStrafe ||
			sTracker.autoRunMode != eAutoRunMode_Off )
		{// Want to be in look turn mode for any character movement
			if( sTracker.mouseMode != eMouseMode_LookTurn )
			{// Smoothly transition to LookTurn if not already in it
				sTracker.mouseModeExpected = eMouseMode_SwapToTurn;
				const EMouseMode aNewMode = checkMouseLookModeTransitions();
				sTracker.mouseModeExpected = eMouseMode_LookAuto;
				return aNewMode;
			}
			return eMouseMode_LookTurn;
		}
		else if( sTracker.mouseMode != eMouseMode_LookTurn &&
				 sTracker.mouseMode != eMouseMode_LookOnly &&
				 sTracker.mouseMode != eMouseMode_LookReady )
		{// Give a frame in LookReady first to let queued move keys register
			return eMouseMode_LookReady;
		}
		else if( sTracker.mouseVelX != 0 ||
				 sTracker.needSafeMouseTurnToLookTransition ||
				 (sTracker.mouseVelY != 0 &&
				  sTracker.mouseMode == eMouseMode_LookReady) )
		{// Want to be in look only mode for horizontal pans while stationary
			// Or if were forced to stop for a safe/slow transition
			// Or for ANY stationary panning if just waiting in LookReady
			if( sTracker.mouseMode != eMouseMode_LookOnly )
			{// Smoothly transition to LookOnly if not already in it
				sTracker.mouseModeExpected = eMouseMode_SwapToLook;
				const EMouseMode aNewMode = checkMouseLookModeTransitions();
				sTracker.mouseModeExpected = eMouseMode_LookAuto;
				return aNewMode;
			}
			return eMouseMode_LookOnly;
		}
		else
		{// Must be LookOnly/Turn/Ready already and don't need to change it yet
			return sTracker.mouseMode;
		}
	}

	if( sTracker.mouseModeExpected == eMouseMode_SwapToLook )
	{
		if( sTracker.autoRunMode == eAutoRunMode_Active &&
			kConfig.mouseLookQuickTurnToLook > 1 )
		{// Holding both buttons together for quick-swap could abort auto-run!
			sTracker.needSafeMouseTurnToLookTransition = true;
		}

		// Avoid leaving _LookTurn until character stops moving
		// and are actively trying to pan camera in X axis
		if( sTracker.mouseMode == eMouseMode_LookTurn &&
			sTracker.keysHeldDown.test(VK_RBUTTON) &&
			(isManuallyMovingCharacter() || sTracker.mouseVelX == 0) )
		{
			if( sTracker.needSafeMouseTurnToLookTransition &&
				sTracker.mouseVelY == 0 )
			{// Need safe/slow transition possibly - get ready for it now
				return eMouseMode_LookReady;
			}
			return eMouseMode_LookTurn;
		}

		if( sTracker.mouseMode == eMouseMode_LookReady )
		{
			// Was expecting looking around and completing slow transition
			// during locked movement state, but movement started again.
			// Likely going to transition back to _LookTurn anyway so do
			// that now, and if not, will just swap back next update with
			// quick-swap now potentially being available.
			if( isManuallyMovingCharacter() )
				return eMouseMode_LookTurn;
			// If not attempting to move camera, continue to wait
			if( sTracker.mouseVelX == 0 && sTracker.mouseVelY == 0 )
				return eMouseMode_LookReady;
		}

		sTracker.mouseModeExpected = eMouseMode_LookOnly;
		return eMouseMode_LookOnly;
	}

	if( sTracker.mouseModeExpected == eMouseMode_SwapToTurn )
	{
		// Immediately swap if actively trying to move character
		// or if LMB isn't being held down anyway
		if( sTracker.mouseMode == eMouseMode_LookTurn ||
			isManuallyMovingCharacter() ||
			!sTracker.keysHeldDown.test(VK_LBUTTON) )
		{
			sTracker.mouseModeExpected = eMouseMode_LookTurn;
			return eMouseMode_LookTurn;
		}

		// Keep just panning camera until stop moving it on X axis
		// (may confusingly delay transition but does make it smoother)
		if( sTracker.mouseMode == eMouseMode_LookOnly &&
			sTracker.mouseVelX != 0 )
		{
			return eMouseMode_LookOnly;
		}

		// Swap when attempt to move camera
		if( sTracker.mouseVelX != 0 || sTracker.mouseVelY != 0 )
		{
			sTracker.mouseModeExpected = eMouseMode_LookTurn;
			return eMouseMode_LookTurn;
		}

		// No character or camera movement - just get ready to swap.
		// Waiting like this prevents instantly snapping movement
		// direction while using auto-run, and allows in-game camera
		// code to reset camera direction to behind character instead.
		return eMouseMode_LookReady;
	}

	DBG_ASSERT(false); // shouldn't be possible to reach here
	return sTracker.mouseModeExpected;
}


static EMouseMode checkMouseLookRestore(EMouseMode theWantedMode)
{
	// This function's purpose is to work around various quirks and issues with
	// MMO clients when you hold a mouse button down for an extended time in
	// order to keep Mouse Look mode active for camera control. In normal KBM
	// play the button would often be held only for short periods, but when
	// using a gamepad you're likely to be in "camera mode" for much longer.

	// Examples of issues this may cause:
	//
	// - In EQ Titanium client for P99, when finish zoning if the mouse button
	// is held down you will get a phantom click at whatever random position
	// the cursor happened to be at, possibly clicking on a UI element.
	//
	// - In some clients, using the chat box will force-drop Mouse Look mode
	// and not resume it even if the button is held down the entire time.
	//
	// - In many clients the cursor is invisible and centered on the screen,
	// and any UI windows covering center-screen might cause quickly switching
	// between Mouse Look modes (LMB vs RMB) to click center-screen on the
	// UI Window and abort Mouse Look mode.
	
	// The solution here is at periodic times and under certain conditions the
	// button will be released and the cursor returned to MouseLookStart to
	// re-start Mouse Look mode. If this fails too many times, will resort to
	// a notice and an attempted restart of controls layers to "cursor mode".

	// If failed too much already, keep using Cursor mode until actually
	// request Cursor mode in the first place (at which time reset fail count).
	if( theWantedMode == eMouseMode_Cursor )
		sTracker.mouseLookFailCount = 0;
	else if( sTracker.mouseLookFailCount > kMaxMouseLookFailCount )
		return eMouseMode_Cursor;

	const bool wantMouseLookMode =
		theWantedMode == eMouseMode_LookOnly ||
		theWantedMode == eMouseMode_LookTurn;
	const bool inMouseLookMode = wantMouseLookMode &&
		(sTracker.mouseMode == eMouseMode_LookOnly ||
		 sTracker.mouseMode == eMouseMode_LookTurn) &&
		(sTracker.keysHeldDown.test(VK_LBUTTON) ||
		 sTracker.keysHeldDown.test(VK_RBUTTON));
	const bool cursorMotionWanted =
		sTracker.mouseVelX != 0 || sTracker.mouseVelY != 0;

	if( sTracker.mouseMode == eMouseMode_LookReady &&
		wantMouseLookMode && !cursorMotionWanted &&
		!isManuallyMovingCharacter() )
	{
		// Already in LookReady mode and no motion requested yet - continue
		theWantedMode = eMouseMode_LookReady;
	}

	if( sTracker.chatBoxWasUsed )
	{
		// Configured to immediately reset on chat box use?
		if( kConfig.mouseLookResetOnChatBox && wantMouseLookMode )
		{
			// Force reset even if moving, but not by releasing and re-pressing
			// the button or that might interfere with chat box input.
			sTracker.mouseVelX = sTracker.mouseVelY = 0;
			theWantedMode = eMouseMode_LookReady;
		}
		sTracker.chatBoxWasUsed = false;
	}
	
	if( kConfig.mouseLookIdleResetTime > 0 )
	{
		// Configured to reset whenever hold still for long enough in Mouse Look
		if( !inMouseLookMode ||
			cursorMotionWanted ||
			sTracker.mouseLookNeededToStrafe ||
			sTracker.mouseLookState == eMouseLookState_Throttle ||
			theWantedMode == eMouseMode_LookReady )
		{// Reset timer to check again after being idle in mouse look mode
			sTracker.mouseLookIdleResetTime =
				gAppRunTime + kConfig.mouseLookIdleResetTime; 
		}
		else if( gAppRunTime >= sTracker.mouseLookIdleResetTime )
		{// Holding still a while in Mouse Look - time to reset MouseLook Mode
			theWantedMode = eMouseMode_LookReady;
		}
		// else - just holding still letting time pass until hits flagged time
	}

	// sTracker.mouseLookPosVerifyTime meanings:
	// 0 = initial check at ML startup
	// Small positive = in correct spot but checking each frame to be sure
	// Small negative = not in correct spot but checking more before fail out
	// Large number = app run time until next periodic re-verify
	const u16 anExpectedVKey =
		theWantedMode == eMouseMode_LookTurn ? VK_RBUTTON : VK_LBUTTON;
	if( inMouseLookMode &&
		theWantedMode != eMouseMode_LookReady &&
		gAppRunTime >= sTracker.mouseLookPosVerifyTime &&
		sTracker.outputMode == eOutputMode_Full &&
		sTracker.keysHeldDown.test(anExpectedVKey) )
	{
		const bool expectedButtonIsPressed =
			keyLockDownRemainingTime(anExpectedVKey) > 0 ||
			(GetAsyncKeyState(anExpectedVKey) & 0x8000) != 0;
		if( !expectedButtonIsPressed )
		{
			// Mouse button isn't being held down despite request for it!
			// User may have forced button release using another device.
			if( sTracker.mouseLookFailCount++ == kMaxMouseLookFailCount )
			{
				logNotice(
					"Mouse Look mode aborted - "
					"detected button not held!");
				// Skip mode transition
				setCurrentMouseMode(eMouseMode_Cursor);
				gFiredSignals.set(
					InputMap::keyBindSignalID(eSpecialKey_FocusLost));
				return eMouseMode_Cursor;
			}
		}

		const POINT& aCursorPos = WindowManager::mouseToOverlayPos();
		POINT anExpectedPos = { 0, 0 };
		const EMouseLookStartStyle kMLStartStyle =
			sTracker.mouseMode == eMouseMode_LookTurn
				? kConfig.turnStartStyle
				: kConfig.lookStartStyle;
		switch(kMLStartStyle)
		{
		case eMouseLookStartStyle_ContinuousMotion:
			// Cursor is just expected to be wherever it happens to be
			anExpectedPos.x = aCursorPos.x;
			anExpectedPos.y = aCursorPos.y;
			break;
		case eMouseLookStartStyle_ImmediateJumpToCenter:
		case eMouseLookStartStyle_MoveThenJumpToCenter:
			// Cursor is expected to be hidden at center-sceren
			anExpectedPos.x = WindowManager::overlayTargetSize().cx / 2;
			anExpectedPos.y = WindowManager::overlayTargetSize().cy / 2;
			break;
		case eMouseLookStartStyle_ImmediateLockToOrigin:
		case eMouseLookStartStyle_MoveThenJumpToOrigin:
			// Cursor is expected to stay at point where first clicked
			anExpectedPos = WindowManager::hotspotToOverlayPos(
				HotspotMap::getHotspot(eSpecialHotspot_MouseLookStart));
			break;
		default:
			DBG_ASSERT(false && "Unknown EMouseLookStartStyle value");
		}
		const LONG aDistX = abs(anExpectedPos.x - aCursorPos.x);
		const LONG aDistY = abs(anExpectedPos.y - aCursorPos.y);

		if( aCursorPos.x < 0 ||
			aCursorPos.x >= WindowManager::overlayTargetSize().cx ||
			aCursorPos.y < 0 ||
			aCursorPos.y >= WindowManager::overlayTargetSize().cy )
		{// Cursor is outside window, hopefully temporarily - just watch for now
			if( sTracker.mouseLookPosVerifyTime <= kMouseLookCursorLeeway )
				sTracker.mouseLookPosVerifyTime = 0;
		}
		else if( aDistX > kMouseLookMaxCursorDeviation ||
				 aDistY > kMouseLookMaxCursorDeviation )
		{// Cursor is NOT (yet) where game puts it during Mouse Look
			// Don't react to this in certain states - just test next update
			if( sTracker.mouseLookState != eMouseLookState_Throttle &&
				expectedButtonIsPressed )
			{
				// Each time not in expected position reduce timer by 1 frame,
				// until reach negative leeway time before declaring failure
				sTracker.mouseLookPosVerifyTime = clamp(
					sTracker.mouseLookPosVerifyTime - gAppFrameTime,
					-kMouseLookCursorLeeway, -gAppFrameTime);
				if( sTracker.mouseLookPosVerifyTime == -kMouseLookCursorLeeway )
				{// Off for a while now
					if( sTracker.mouseLookFailCount == kMaxMouseLookFailCount )
					{
						logNotice(
							"Failed to start Mouse Look mode - "
							"check [Hotspots]/MouseLookStart position!");
						theWantedMode = eMouseMode_Cursor;
						gFiredSignals.set(
							InputMap::keyBindSignalID(eSpecialKey_FocusLost));
						++sTracker.mouseLookFailCount;
					}
					else if( setKeyDown(anExpectedVKey, false) == eResult_Ok )
					{// Retry from start by releasing button
						disDebugPrint(
							"Emergency restart ML mode!"
							"(was %d x %d should be %d x %d!)\n",
							aCursorPos.x, aCursorPos.y,
							anExpectedPos.x, anExpectedPos.y);
						++sTracker.mouseLookFailCount;
					}
				}
			}
		}
		else
		{// Cursor IS where expected!
			// _WaitForGameJump halts all movement until at least register
			// a single jump to expected position, so switch immediately to
			// the more lenient _Verify state for now
			if( sTracker.mouseLookState == eMouseLookState_WaitForGameJump )
				sTracker.mouseLookState = eMouseLookState_Verify;

			if( sTracker.mouseLookPosVerifyTime <= kMouseLookCursorLeeway )
			{// Make sure cursor position has stabilized by checking a few times
				sTracker.mouseLookPosVerifyTime = max(gAppFrameTime,
					sTracker.mouseLookPosVerifyTime + gAppFrameTime);
			}
			else
			{// Everything seems fine - can wait a while for next re-check
				sTracker.mouseLookFailCount = 0;
				sTracker.mouseLookPosVerifyTime =
					gAppRunTime + kMouseLookCursorPosReCheckRate;
				// Can possibly report fully stabilized Mouse Look mode now
				switch(kMLStartStyle)
				{
				case eMouseLookStartStyle_ImmediateJumpToCenter:
				case eMouseLookStartStyle_MoveThenJumpToCenter:
					// A verified jump to center means clearly stabilized,
					// even if were throttling before this point
					sTracker.mouseLookState = eMouseLookState_Stable;
				default:
					// Only change current state if just _Verify -
					// otherwise could incorrectly abort _Throttling state!
					if( sTracker.mouseLookState == eMouseLookState_Verify )
						sTracker.mouseLookState = eMouseLookState_Stable;
					break;
				}
			}
		}
	}

	return theWantedMode;
}


static EMouseMode getNextMouseMode()
{
	EMouseMode aMouseMode = eMouseMode_Cursor;

	if( sTracker.outputMode == eOutputMode_NeedCursor ||
		sTracker.outputMode == eOutputMode_MouseOnly )
	{// Output restricted to always be in cursor mode
		return aMouseMode;
	}

	aMouseMode = checkMouseLookModeTransitions();
	aMouseMode = checkMouseLookRestore(aMouseMode);

	return aMouseMode;
}


static void startMouseLookMode(int theKey)
{
	// Don't let mouse look register as just a click - even if in the
	// mode for a very short time - by forcing a long hold time OR a
	// minimum movement amount first, so game registers it as a "drag"
	sTracker.mouseLookDragX = sTracker.mouseLookDragY = 0;
	switch(theKey)
	{
	case VK_LBUTTON:
		sTracker.mouseLLockTime = gAppRunTime + kConfig.mouseLookMinHoldTime;
		break;
	case VK_RBUTTON:
		sTracker.mouseRLockTime = gAppRunTime + kConfig.mouseLookMinHoldTime;
		break;
	default:
		DBG_ASSERT(false && "Invalid key value to start a mouse look mode");
		return;
	}

	// Decide how to initialize Mouse Look mode based on how this game behaves
	const EMouseLookStartStyle kMLStartStyle =
		sTracker.mouseMode == eMouseMode_LookTurn
			? kConfig.turnStartStyle
			: kConfig.lookStartStyle;
	switch(kMLStartStyle)
	{
	case eMouseLookStartStyle_MoveThenJumpToCenter:
	case eMouseLookStartStyle_MoveThenJumpToOrigin:
	case eMouseLookStartStyle_ContinuousMotion:
		// Keep initial mouse movement throttled as a guard against cursor
		// zooming off to UI before game registers it as mouse look starting
		sTracker.mouseLookState = eMouseLookState_Throttle;
		break;
	case eMouseLookStartStyle_ImmediateJumpToCenter:
		// Don't allow movement until game jumps cursor to center
		sTracker.mouseLookThrottleVelCapSq = 0;
		sTracker.mouseLookState = eMouseLookState_WaitForGameJump;
		break;
	case eMouseLookStartStyle_ImmediateLockToOrigin:
		// Allow immediate full movement but verify don't leave origin point
		sTracker.mouseLookThrottleVelCapSq = 0;
		sTracker.mouseLookState = eMouseLookState_Verify;
		break;
	}
	// Initialize testing for Mouse Look not initializing as expected by game
	sTracker.mouseLookPosVerifyTime = 0;
}


static bool tryQuickReleaseHeldKey(int theVKey, KeyWantDownStatus& theStatus)
{
	// If multiple gamepad buttons are tied to the same key and more than one
	// is held down, we "release" the key by just decrementing a counter
	if( theStatus.depth > 1 )
	{
		--theStatus.depth;
		return true;
	}

	const int aBaseVKey = theVKey & kVKeyMask;
	DBG_ASSERT((theVKey & ~(kVKeyMask | kVKeyModsMask)) == 0);
	DBG_ASSERT(aBaseVKey);

	// Don't release yet if not actually pressed
	if( !theStatus.pressed || !sTracker.keysHeldDown.test(aBaseVKey) )
		return false;

	// In most target apps, releasing a mouse button can itself count as
	// an action being taken (a "click"), whereas a keyboard key generally
	// only means to stop doing an action (like stop moving forward). Thus
	// the target app will check modifier keys on a mouse up event to see
	// if it is a shift-click vs ctrl-click vs normal click, but for keyboard
	// keys usually only cares about the modifiers when the key is pressed.
	// Therefore if the "key" is a mouse button, need to make sure all related
	// modifier keys like Shift are held before releasing the mouse button!
	if( isMouseButton(theVKey) && !requiredModKeysAreAlreadyHeld(theVKey) )
		return false;

	// Make sure no other keysWantDown uses this same base key
	for(KeysWantDownMap::iterator itr = sTracker.keysWantDown.begin();
		itr != sTracker.keysWantDown.end(); ++itr)
	{
		// If find another entry wants this same base key to stay down,
		// don't actually release the key but act as if did so, and let
		// the other entry actually release the key when it is done.
		const int aTestVKey = itr->first & (kVKeyMask | kVKeyModsMask);
		const int aTestBaseVKey = aTestVKey & kVKeyMask;

		if( aTestVKey != theVKey &&
			aTestBaseVKey == aBaseVKey &&
			itr->second.pressed &&
			itr->second.depth > 0 )
		{
			theStatus.depth = 0;
			theStatus.pressed = false;
			return true;
		}
	}

	// Now attempt to actually release the key (may be locked down though)
	if( setKeyDown(aBaseVKey, false) == eResult_Ok )
	{
		theStatus.depth = 0;
		theStatus.pressed = false;
		return true;
	}

	return false;
}


static bool tryQuickSendKeyCommand(const Command& theCommand)
{
	switch(theCommand.type)
	{
	case eCmdType_Invalid:
	case eCmdType_Empty:
	case eCmdType_Defer:
	case eCmdType_Unassigned:
	case eCmdType_DoNothing:
		// Can always instantly do nothing
		return true;
	case eCmdType_PressAndHoldKey:
		if( sTracker.outputMode != eOutputMode_MouseOnly )
		{
			const int aVKey = theCommand.vKey;
			const int aBaseVKey = aVKey & kVKeyMask;
			DBG_ASSERT(aBaseVKey != 0);
			DBG_ASSERT((aVKey & ~(kVKeyMask | kVKeyModsMask)) == 0);
			KeyWantDownStatus& aKeyStatus =
				sTracker.keysWantDown.findOrAdd(dropTo<u16>(aVKey));
			if( isSafeAsyncKey(aVKey) && aKeyStatus.queued <= 0 )
			{// Can possibly press right away
				if( aKeyStatus.depth > 0 )
				{// Already have another request to hold this key
					++aKeyStatus.depth;
					if( theCommand.hasKeybindSignal )
						signalKeyBindUsed(theCommand);
					return true;
				}
				if( setKeyDown(aBaseVKey, true) == eResult_Ok )
				{// Was able to press the key now
					aKeyStatus.depth = 1;
					aKeyStatus.pressed = true;
					aKeyStatus.queued = 0;
					if( theCommand.hasKeybindSignal )
						signalKeyBindUsed(theCommand);
					return true;
				}
			}
			++aKeyStatus.queued;
		}
		break;
	case eCmdType_ReleaseKey:
		{
			const int aVKey = theCommand.vKey;
			const int aBaseVKey = aVKey & kVKeyMask;
			DBG_ASSERT(aBaseVKey != 0);
			DBG_ASSERT((aVKey & ~(kVKeyMask | kVKeyModsMask)) == 0);
			KeyWantDownStatus& aKeyStatus =
				sTracker.keysWantDown.findOrAdd(dropTo<u16>(aVKey));
			if( aKeyStatus.queued <= 0 )
			{// Try releasing the key right away
				if( tryQuickReleaseHeldKey(aVKey, aKeyStatus) )
					return true;
			}
		}
		break;
	case eCmdType_TapKey:
		if( sTracker.outputMode != eOutputMode_MouseOnly )
		{
			const int aVKey = theCommand.vKey;
			const int aBaseVKey = aVKey & kVKeyMask;
			DBG_ASSERT(aBaseVKey != 0);
			DBG_ASSERT((aVKey & ~(kVKeyMask | kVKeyModsMask)) == 0);
			// Try tapping the key right away instead of queueing it
			if( isSafeAsyncKey(aVKey) &&
				!sTracker.keysHeldDown.test(aBaseVKey) &&
				setKeyDown(aBaseVKey, true) == eResult_Ok )
			{// Was able to press the key now
				return true;
			}
		}
		break;
	case eCmdType_VKeySequence:
	case eCmdType_ChatBoxString:
		// No method for quick execution but is a valid command type
		break;
	case eCmdType_TriggerKeyBind:
		{
			if( tryQuickSendKeyCommand(
					InputMap::keyBindCommand(theCommand.keyBindID)) )
			{
				signalKeyBindUsed(theCommand, false);
				return true;
			}
		}
		break;
	case eCmdType_MouseWheel:
		if( theCommand.mouseWheelMotionType == eMouseWheelMotion_Jump )
		{
			if( theCommand.count >= 1 &&
				(theCommand.dir == eCmdDir_Up ||
				 theCommand.dir == eCmdDir_Down) )
			{
				return false;
			}
			break;
		}
		// fall through
	default:
		DBG_ASSERT(false && "Invalid command type for sendkeyCommand()!");
		break;
	}

	return false;
}


static bool forceReleaseAllMoveKeys()
{
	// This prevents move keys from being held, as well as prevents both mouse
	// buttons being held together (since that causes forward movement) and
	// prevents horizontal mouse movement while holding RMB (since that causes
	// turning). Cleared once none of the above are being requested by user.
	sTracker.charMoveForceStopped = true;
	sTracker.needSafeMouseTurnToLookTransition =
		kConfig.mouseLookQuickTurnToLook > 1;

	for(int i = eSpecialKey_FirstMove; i <= eSpecialKey_LastMove; ++i)
	{
		const u16 aVKey = InputMap::keyForSpecialAction(ESpecialKey(i));
		if( !aVKey )
			continue;
		if( sTracker.keysHeldDown.test(aVKey) )
		{
			sTracker.charMoveRequestedThisUpdate = true;
			// If key couldn't be released yet return false so try again
			if( setKeyDown(aVKey, false) != eResult_Ok )
				return false;
		}
		for(KeysWantDownMap::iterator itr =
			sTracker.keysWantDown.begin();
			itr != sTracker.keysWantDown.end(); ++itr)
		{
			if( (itr->first & kVKeyMask) == aVKey && itr->second.depth > 0 )
			{
				itr->second.depth = 0;
				itr->second.pressed = false;
				sTracker.charMoveRequestedThisUpdate = true;
			}
		}
	}

	if( sTracker.keysHeldDown.test(VK_RBUTTON) )
	{
		// Since RMB held can = mouse look turn which counts as char motion,
		// make sure sTracker.charMoveForceStopped does not insta-clear.
		sTracker.charMoveRequestedThisUpdate = true;
		// Both mouse buttons down at once also counts as a movement key,
		// since in most MMO's this causes forward movement, so keep trying
		// to halt until at least one of them is released
		if( sTracker.keysHeldDown.test(VK_LBUTTON) )
			return false;
	}

	// Abort auto-run modes as well
	if( sTracker.autoRunMode != eAutoRunMode_Off )
	{
		sTracker.charMoveRequestedThisUpdate = true;
		sTracker.autoRunMode = eAutoRunMode_Off;
		if( (sTracker.autoRunMode == eAutoRunMode_Started ||
			 sTracker.autoRunMode == eAutoRunMode_Active) &&
			InputMap::keyForSpecialAction(eSpecialKey_AutoRun) )
		{// Need to tap a movement key to halt true auto-run
			// Want to try again next update, so set halt as backup key
			DBG_ASSERT(sTracker.backupQueuedKey == 0);
			DBG_ASSERT(sTracker.nextQueuedKey ==
				(kVKeyForceReleaseFlag | kVkeyCancelMove));
			sTracker.backupQueuedKey = sTracker.nextQueuedKey;
			sTracker.nextQueuedKey =
				InputMap::keyForSpecialAction(eSpecialKey_MoveB);
			return false;
		}
	}

	return true;
}


static void debugPrintInputVector()
{
#ifdef INPUT_DISPATCHER_DEBUG_PRINT_SENT_INPUT

	for(int i = 0, end = intSize(sTracker.inputs.size()); i < end; ++i)
	{
		Input anInput = sTracker.inputs[i];
		if( anInput.type == INPUT_MOUSE )
		{
			switch(anInput.mi.dwFlags)
			{
			case MOUSEEVENTF_LEFTDOWN: disDebugPrint("LMB pressed\n"); break;
			case MOUSEEVENTF_LEFTUP: disDebugPrint("LMB released\n"); break;
			case MOUSEEVENTF_RIGHTDOWN: disDebugPrint("RMB pressed\n"); break;
			case MOUSEEVENTF_RIGHTUP: disDebugPrint("RMB released\n"); break;
			case MOUSEEVENTF_MIDDLEDOWN: disDebugPrint("MMB pressed\n"); break;
			case MOUSEEVENTF_MIDDLEUP: disDebugPrint("MMB released\n"); break;
			case MOUSEEVENTF_MOVE:
				#ifdef INPUT_DISPATCHER_DEBUG_PRINT_SENT_MOUSE_MOTION
				{
					disDebugPrint("Mouse vel: %dx x %dy\n",
						anInput.mi.dx, anInput.mi.dy);
				}
				#endif
				break;
			case MOUSEEVENTF_WHEEL:
				#ifdef INPUT_DISPATCHER_DEBUG_PRINT_SENT_MOUSE_MOTION
				{
					disDebugPrint("Mouse wheel: %.02f steps\n",
						double(-int(anInput.mi.mouseData)) / WHEEL_DELTA);
				}
				#endif
				break;
			case MOUSEEVENTF_MOVEABSOLUTE:
				if( !sTracker.mouseJumpRequested ||
					!sTracker.mouseJumpInterpolate )
				{
					POINT aPos = { anInput.mi.dx, anInput.mi.dy };
					aPos = WindowManager::normalizedMouseToOverlayPos(aPos);
					disDebugPrint("Jumped cursor to %dx x %dy\n",
						aPos.x, aPos.y);
				}
				#ifdef INPUT_DISPATCHER_DEBUG_PRINT_SENT_MOUSE_MOTION
				else
				{
					POINT anOldPos = WindowManager::mouseToOverlayPos();
					POINT aPos = { anInput.mi.dx, anInput.mi.dy };
					aPos = WindowManager::normalizedMouseToOverlayPos(aPos);
					disDebugPrint(
						"Mouse shifted by: %dx x %dy to reach %d x %d\n",
						aPos.x - anOldPos.x, aPos.y - anOldPos.y,
						aPos.x, aPos.y);
				}
				#endif
				break;
			}
		}
		else if( anInput.type == INPUT_KEYBOARD )
		{
			disDebugPrint("%s %s\n",
				virtualKeyToName(anInput.ki.wVk).c_str(),
				(anInput.ki.dwFlags & KEYEVENTF_KEYUP)
					? "released" : "pressed");
		}
	}
#endif
}


static void flushInputVector()
{
	debugPrintInputVector();
	if( sTracker.outputMode == eOutputMode_None )
		sTracker.inputs.clear();
	if( !sTracker.inputs.empty() )
	{
		if( kConfig.useScanCodes )
		{// Convert Virtual-Key Codes into scan codes
			for(int i = 0, end = intSize(sTracker.inputs.size()); i < end; ++i)
			{
				if( sTracker.inputs[i].type == INPUT_KEYBOARD )
				{
					sTracker.inputs[i].ki.wScan = dropTo<WORD>(0xFFFF &
						MapVirtualKey(sTracker.inputs[i].ki.wVk, 0));
					switch(sTracker.inputs[i].ki.wVk)
					{
					case VK_LEFT: case VK_UP: case VK_RIGHT: case VK_DOWN:
					case VK_PRIOR: case VK_NEXT: case VK_END: case VK_HOME:
					case VK_INSERT: case VK_DELETE: case VK_DIVIDE:
					case VK_LWIN: case VK_RWIN:
						sTracker.inputs[i].ki.wScan |= 0xE000;
						sTracker.inputs[i].ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;
					}
					sTracker.inputs[i].ki.dwFlags |= KEYEVENTF_SCANCODE;
					sTracker.inputs[i].ki.wVk = 0;
				}
			}
		}
 		SendInput(
			UINT(sTracker.inputs.size()),
			static_cast<INPUT*>(&sTracker.inputs[0]),
			sizeof(INPUT));
		sTracker.inputs.clear();
	}
}


//------------------------------------------------------------------------------
// Global Functions
//------------------------------------------------------------------------------

void loadProfile()
{
	kConfig.load();
}


void loadProfileChanges()
{
	const Profile::SectionsMap& theProfileMap = Profile::changedSections();
	if( theProfileMap.contains("Gamepad") ||
		theProfileMap.contains("Mouse") ||
		theProfileMap.contains("System") )
	{
		kConfig.load();
	}
}


void cleanup()
{
	forceReleaseHeldKeys();
	sTracker = DispatchTracker();
}


void forceReleaseHeldKeys()
{
	// Need to release all keys and restore mouse cursor, but to prevent
	// issues with active game running (like sudden camera jumps),
	// must still respect all lockout timers via Sleep() if needed
	sTracker.mouseJumpRequested = false;
	for(;;)
	{
		for(int aVKey = sTracker.keysHeldDown.firstSetBit();
			aVKey < sTracker.keysHeldDown.size();
			aVKey = sTracker.keysHeldDown.nextSetBit(aVKey+1))
		{
			setKeyDown(aVKey, false);
		}
		for(KeysWantDownMap::iterator itr =
			sTracker.keysWantDown.begin();
			itr != sTracker.keysWantDown.end(); ++itr)
		{
			if( itr->second.depth > 0 )
			{
				itr->second.depth = 0;
				itr->second.pressed = false;
			}
		}
		if( sTracker.mouseJumpRequested )
		{
			if( !verifyCursorJumpedTo(sTracker.mouseJumpDest) )
			{
				jumpMouseToPos(sTracker.mouseJumpDest);
				sTracker.mouseJumpFinishedTime = 0;
			}
		}
		else if( sTracker.mouseMode != eMouseMode_Cursor &&
				 sTracker.keysHeldDown.none() &&
				 !sTracker.mouseJumpRequested &&
				 gAppRunTime >= sTracker.mouseJumpAllowedTime )
		{
			sTracker.mouseJumpDest = WindowManager::hotspotToOverlayPos(
				HotspotMap::getHotspot(eSpecialHotspot_LastCursorPos));
			sTracker.mouseJumpToMode = eMouseMode_Cursor;
			sTracker.mouseJumpRequested = true;
			sTracker.mouseJumpInterpolate = false;
			jumpMouseToPos(sTracker.mouseJumpDest);
			sTracker.mouseJumpFinishedTime = 0;
		}
		flushInputVector();
		if( sTracker.keysHeldDown.none() &&
			sTracker.mouseMode == eMouseMode_Cursor )
		{
			sTracker.lastLostFocusTime = gAppRunTime;
			return;
		}
		Sleep(DWORD(max(1, gAppTargetFrameTime / 2)));
		mainTimerUpdate();
	}
}


void update()
{
	// Update timers
	// -------------
	if( sTracker.queuePauseTime > 0 )
		sTracker.queuePauseTime -= gAppFrameTime;

	// Update output mode
	// ------------------
	#ifdef INPUT_DISPATCHER_DEBUG_PRINT_SENT_INPUT
	const EOutputMode oldMode = sTracker.outputMode;
	#endif
	#ifdef INPUT_DISPATCHER_SIMULATION_ONLY
		sTracker.outputMode = eOutputMode_None;
	#else
	{
		HWND aForegroundWindow = GetForegroundWindow();
		if( aForegroundWindow == WindowManager::mainHandle() )
		{// Don't send keyboard keys to own main window
			if( sTracker.outputMode != eOutputMode_MouseOnly )
			{
				sTracker.outputMode = eOutputMode_MouseOnly;
				sTracker.lastLostFocusTime = gAppRunTime;
			}
		}
		else
		{
			HWND aTargetWindow =
				TargetApp::targetWindowRequested()
					? TargetApp::targetWindowHandle()
					: aForegroundWindow;
			if( !aTargetWindow || WindowManager::toolbarHandle() )
			{// Need a target window to use mouse modes other than "cursor"
				sTracker.outputMode = eOutputMode_NeedCursor;
			}
			else if( aTargetWindow != aForegroundWindow )
			{// Don't send keyboard keys to anything besides target
				if( sTracker.outputMode != eOutputMode_MouseOnly )
				{
					sTracker.outputMode = eOutputMode_MouseOnly;
					sTracker.lastLostFocusTime = gAppRunTime;
				}
			}
			else
			{// Target is ready to receive all forms of output
				sTracker.outputMode = eOutputMode_Full;
			}
		}
	}
	#endif
	#ifdef INPUT_DISPATCHER_DEBUG_PRINT_SENT_INPUT
	if( sTracker.outputMode != oldMode )
	{
		disDebugPrint("Output mode changed to: %s\n",
			sTracker.outputMode == eOutputMode_None ? "None" :
			sTracker.outputMode == eOutputMode_MouseOnly ? "Mouse Only" :
			sTracker.outputMode == eOutputMode_NeedCursor ? "No Mouse Look" :
			"Full Output");
	}
	#endif

	// Update mouse mode
	// -----------------
	if( sTracker.mouseJumpRequested &&
		verifyCursorJumpedTo(sTracker.mouseJumpDest) )
	{// Clear .mouseJumpRequested flag once verified destination reached
		sTracker.mouseJumpRequested = false;
	}
	if( !sTracker.nextQueuedKey &&
		!sTracker.backupQueuedKey &&
		!sTracker.mouseJumpRequested &&
		!sTracker.chatBoxActive &&
		(!sTracker.longTaskInProgress ||
		 (sTracker.queuePauseTime > 0 &&
		  !sTracker.queue.frontTaskHasMouseClick())) )
	{// No tasks in progress that mouse mode change could interfere with

		EMouseMode aNextMouseMode = getNextMouseMode();
		bool wantDifferentMode = aNextMouseMode != sTracker.mouseMode;
		bool mouseMoving = sTracker.mouseVelX != 0 || sTracker.mouseVelY != 0;
		bool holdingLMB = sTracker.keysHeldDown.test(VK_LBUTTON);
		bool holdingRMB = sTracker.keysHeldDown.test(VK_RBUTTON);
		const u16 aMouseLookStartKey = dropTo<u16>(
			((aNextMouseMode == eMouseMode_LookOnly) ? VK_LBUTTON : VK_RBUTTON)
			| kVKeyForMouseLookFlag | kVKeyHoldFlag);
		const u16 anAltMouseLookKey = aNextMouseMode == eMouseMode_LookOnly
			? VK_RBUTTON : VK_LBUTTON;

		switch(sTracker.mouseMode)
		{
		case eMouseMode_Default:
		case eMouseMode_Hide:
		case eMouseMode_LookReady:
		case eMouseMode_JumpClicked:
			// Mouse is never considered actually moving
			mouseMoving = false;
			break;
		case eMouseMode_PostMoveTo:
		case eMouseMode_PostJump:
			// If mouse was jumped but didn't click after the jump, or used
			// interpolated move, just directly transform into cursor mode
			setCurrentMouseMode(eMouseMode_Cursor);
			wantDifferentMode = false;
			break;
		case eMouseMode_LookTurn:
			if( wantDifferentMode )
			{
				// Don't exit LookTurn mode while holding a turn key directly
				// or it may change from strafing to turning.
				const u16 aTurnLKey =
					InputMap::keyForSpecialAction(eSpecialKey_TurnL);
				const u16 aTurnRKey =
					InputMap::keyForSpecialAction(eSpecialKey_TurnR);
				if( (aTurnLKey && sTracker.keysHeldDown.test(aTurnLKey)) ||
					(aTurnRKey && sTracker.keysHeldDown.test(aTurnRKey)) )
				{
					// If key is being held as part of auto-strafe-run in X,
					// abort that first so aren't stuck in LookTurn mode
					if( sTracker.autoRunMode == eAutoRunMode_LockedX )
						sTracker.autoRunMode = eAutoRunMode_Off;
					else if( sTracker.autoRunMode == eAutoRunMode_LockedXY )
						sTracker.autoRunMode = eAutoRunMode_LockedY;
					wantDifferentMode = false;
					break;
				}
			}
			// fall through
		case eMouseMode_LookOnly:
			// If not holding a mouse button in a _Look mode, it must have been
			// force-released, so re-activate the mode
			if( sTracker.mouseMode == aNextMouseMode &&
				!holdingLMB && !holdingRMB )
			{
				wantDifferentMode = true;
			}
			// Allow transitioning between look modes even while moving mouse,
			// and if mouse isn't actually able to move due to being locked
			// (mode still starting up) then clear mouseMoving flag.
			if( aNextMouseMode == eMouseMode_LookOnly ||
				aNextMouseMode == eMouseMode_LookTurn ||
				sTracker.mouseLookState == eMouseLookState_WaitForGameJump ||
				(!holdingLMB && !!holdingRMB) )
			{
				mouseMoving = false;
			}
			// Don't prevent changing modes from holding a button if that
			// mode is always supposed to be holding that button anyway
			// (unless that button is locked down and can't be released yet)
			if( sTracker.mouseMode == eMouseMode_LookTurn &&
				keyLockDownRemainingTime(VK_RBUTTON) == 0 )
			{
				holdingRMB = false;
			}
			if( sTracker.mouseMode == eMouseMode_LookOnly &&
				keyLockDownRemainingTime(VK_LBUTTON) == 0 )
			{
				holdingLMB = false;
			}
			break;
		case eMouseMode_Cursor:
			// Allow switching to a MouseLook mode even while cursor is moving
			// (but only to LookReady initially to give a frame for any move
			// keys requested to be held down first)
			if( mouseMoving && wantDifferentMode &&
				!holdingLMB && !holdingRMB &&
				(aNextMouseMode == eMouseMode_LookOnly ||
				 aNextMouseMode == eMouseMode_LookTurn ||
				 aNextMouseMode == eMouseMode_LookReady) )
			{
				mouseMoving = false;
				aNextMouseMode = eMouseMode_LookReady;
			}
			break;
		}

		if( wantDifferentMode && !mouseMoving && !holdingLMB && !holdingRMB )
		{// Mouse mode wants changing and mouse isn't otherwise busy
			switch(aNextMouseMode)
			{
			case eMouseMode_Cursor:
				if( sTracker.outputMode == eOutputMode_NeedCursor ||
					sTracker.outputMode == eOutputMode_MouseOnly )
				{// Skip restore jump if cursor mode being forced
					setCurrentMouseMode(eMouseMode_Cursor);
				}
				else
				{// Jump cursor to last normal cursor position
					sTracker.mouseJumpDest = WindowManager::hotspotToOverlayPos(
						HotspotMap::getHotspot(eSpecialHotspot_LastCursorPos));
					sTracker.mouseJumpToMode = aNextMouseMode;
					sTracker.mouseJumpRequested = true;
					sTracker.mouseJumpInterpolate = false;
					sTracker.mouseAllowMidJumpControl = false;
				}
				break;
			case eMouseMode_LookTurn:
				if( sTracker.mouseMode != eMouseMode_JumpClicked )
				{
					// Don't start look turn mode while holding a turn key,
					// or turning may suddenly become strafing
					const u16 aTurnLKey =
						InputMap::keyForSpecialAction(eSpecialKey_TurnL);
					const u16 aTurnRKey =
						InputMap::keyForSpecialAction(eSpecialKey_TurnR);
					if( (aTurnLKey && sTracker.keysHeldDown.test(aTurnLKey)) ||
						(aTurnRKey && sTracker.keysHeldDown.test(aTurnRKey)) )
					{
						break;
					}
				}
				// fall through
			case eMouseMode_LookOnly:
				if( sTracker.mouseMode == eMouseMode_JumpClicked )
				{// Give one more update to process queue before resuming
					// (in case have multiple jump-clicks queued in a row)
					setCurrentMouseMode(eMouseMode_Default);
				}
				else if( sTracker.mouseMode == eMouseMode_LookReady )
				{// Skip position jump and just hold the button
					setCurrentMouseMode(aNextMouseMode);
					sTracker.nextQueuedKey = aMouseLookStartKey;
					sTracker.needSafeMouseTurnToLookTransition = false;
				}
				else if( ((sTracker.mouseMode == eMouseMode_LookTurn &&
						   kConfig.mouseLookQuickTurnToLook > 0 &&
						   !sTracker.needSafeMouseTurnToLookTransition) ||
						  (sTracker.mouseMode == eMouseMode_LookOnly &&
						   kConfig.mouseLookQuickLookToTurn > 0)) &&
						 !sTracker.charMoveForceStopped &&
						 sTracker.keysHeldDown.test(anAltMouseLookKey) &&
						 sTracker.mouseLookState == eMouseLookState_Stable )
				{// Skip full initialization of Mouse Look and swap buttons
					// Get how long both buttons should be down together
					int bothPressedTime =
						aNextMouseMode == eMouseMode_LookTurn
							? kConfig.mouseLookQuickLookToTurn
							: kConfig.mouseLookQuickTurnToLook;
					// Special setting of 1 means release and press same frame
					if( bothPressedTime == 1 ) bothPressedTime = 0;
					const int anOldButtonLockDownTime =
						keyLockDownRemainingTime(anAltMouseLookKey);
					if( anOldButtonLockDownTime <= bothPressedTime &&
						(bothPressedTime > 0 ||
						 setKeyDown(anAltMouseLookKey, false) == eResult_Ok) )
					{// Ready to press new button now
						sTracker.mouseClickAllowedTime = 0;
						if( setKeyDown(aMouseLookStartKey & kVKeyMask, true)
								== eResult_Ok )
						{// New button successfully pressed!
							setCurrentMouseMode(aNextMouseMode);
							startMouseLookMode(aMouseLookStartKey & kVKeyMask);
							// Skip initial throttling and so on
							sTracker.mouseLookState = eMouseLookState_Stable;
							sTracker.mouseLookPosVerifyTime = gAppFrameTime;
							if( bothPressedTime > 0 )
							{// Have both buttons held at same time briefly
								lockKeyDownFor(
									anAltMouseLookKey, bothPressedTime);
								// Pause queue until swap fully finished
								sTracker.queuePauseTime = max(
									sTracker.queuePauseTime,
									bothPressedTime);
								if( (anAltMouseLookKey == VK_LBUTTON &&
									 sTracker.mouseLLockTime == 0) ||
									(anAltMouseLookKey == VK_RBUTTON &&
									 sTracker.mouseRLockTime == 0) )
								{
									// When moved enough to abort button lock
									// time in previous mode, brief taps of
									// one button while holding the other
									// should only count as movement request
									// and not a "click" (drop item etc), so
									// no need for these special lock timers.
									sTracker.mouseRLockTime = 0;
									sTracker.mouseLLockTime = 0;
								}
							}
						}
					}
				}
				else if( !sTracker.queue.mouseJumpQueued() )
				{// Jump cursor to safe spot for initial click
					sTracker.mouseJumpDest = WindowManager::hotspotToOverlayPos(
						HotspotMap::getHotspot(eSpecialHotspot_MouseLookStart));
					sTracker.mouseJumpToMode = aNextMouseMode;
					sTracker.mouseJumpRequested = true;
					sTracker.mouseJumpInterpolate = false;
					sTracker.mouseAllowMidJumpControl = false;
					// Queue holding down the appropriate mouse button after
					sTracker.nextQueuedKey = aMouseLookStartKey;
					sTracker.needSafeMouseTurnToLookTransition = false;
				}
				break;
			case eMouseMode_Hide:
				// Can't actually hide cursor without messing with target app
				// (or using _Look which can cause undesired side effects)
				// so just move it out of the way (bottom corner usually)
				if( !sTracker.queue.mouseJumpQueued() )
				{
					sTracker.mouseJumpDest = WindowManager::hotspotToOverlayPos(
						HotspotMap::getHotspot(eSpecialHotspot_MouseHidden));
					sTracker.mouseJumpToMode = aNextMouseMode;
					sTracker.mouseJumpRequested = true;
					sTracker.mouseJumpInterpolate = false;
					sTracker.mouseAllowMidJumpControl = false;
				}
				break;
			case eMouseMode_LookReady:
				// Just jump to mouse look start position and wait until
				// attempt to move mouse to start actual look mode
				if( !sTracker.queue.mouseJumpQueued() )
				{
					sTracker.mouseJumpDest = WindowManager::hotspotToOverlayPos(
						HotspotMap::getHotspot(eSpecialHotspot_MouseLookStart));
					sTracker.mouseJumpToMode = aNextMouseMode;
					sTracker.mouseJumpRequested = true;
					sTracker.mouseJumpInterpolate = false;
					sTracker.mouseAllowMidJumpControl = false;
					sTracker.needSafeMouseTurnToLookTransition = false;
				}
				break;
			default:
				DBG_ASSERT(false && "Invalid mouse mode wanted value!");
			}
		}
	}


	// Update queue
	// ------------
	if( sTracker.backupQueuedKey && !sTracker.nextQueuedKey )
	{
		sTracker.nextQueuedKey = sTracker.backupQueuedKey;
		sTracker.backupQueuedKey = 0;
	}
	while(sTracker.nextQueuedKey == 0 &&
		  !sTracker.queue.empty() &&
		  (sTracker.queuePauseTime <= 0 ||
		   (sTracker.allowFastTasksDuringQueuePause &&
		    sTracker.queue.hasFastTaskReady())))
	{
		const DispatchTask& aCurrTask = sTracker.queue.front();
		int aTaskProgress = aCurrTask.progress;

		const bool taskIsPastDue =
			aTaskProgress == 0 &&
			aCurrTask.queuedTime < (gAppRunTime - kConfig.maxTaskQueuedTime);

		Command aCmd = aCurrTask.cmd;
		if( aCurrTask.cmd.type == eCmdType_TriggerKeyBind )
		{
			do {
				aCmd = InputMap::keyBindCommand(aCmd.keyBindID);
			} while(aCmd.type == eCmdType_TriggerKeyBind);

			if( !taskIsPastDue &&
				aTaskProgress == 0 &&
				aCmd.type != eCmdType_ChatBoxString )
			{// Chat box strings wait to send signal once complete instead
				signalKeyBindUsed(aCurrTask.cmd);
			}
		}
		EResult aTaskResult = eResult_TaskCompleted;

		switch(aCmd.type)
		{
		case eCmdType_Invalid:
		case eCmdType_Empty:
		case eCmdType_Defer:
		case eCmdType_Unassigned:
		case eCmdType_DoNothing:
			// Must have been an empty _TriggerKeyBind - task complete!
			break;
		case eCmdType_PressAndHoldKey:
			DBG_ASSERT(aCmd.vKey != 0);
			DBG_ASSERT((aCmd.vKey & ~(kVKeyMask | kVKeyModsMask)) == 0);
			{// Just set want the key/combo pressed
				KeyWantDownStatus& aKeyStatus =
					sTracker.keysWantDown.findOrAdd(aCmd.vKey);
				--aKeyStatus.queued;
				if( aKeyStatus.depth > 0 )
				{
					++aKeyStatus.depth;
				}
				else
				{
					aKeyStatus.depth = 1;
					aKeyStatus.pressed = false;
				}
				if( !taskIsPastDue && aCmd.hasKeybindSignal )
					signalKeyBindUsed(aCmd);
				if( !outputModeAllowsKeyPress(aCmd.vKey) &&
					aCurrTask.queuedTime > sTracker.lastLostFocusTime )
				{
					TargetApp::tryFocusOnTargetWindow();
				}
			}
			break;
		case eCmdType_ReleaseKey:
			DBG_ASSERT(aCmd.vKey != 0);
			DBG_ASSERT((aCmd.vKey & ~(kVKeyMask | kVKeyModsMask)) == 0);
			{
				KeyWantDownStatus& aKeyStatus =
					sTracker.keysWantDown.findOrAdd(aCmd.vKey);
				// Do nothing if key has no active hold requests
				// (such as after force-released by kVKeyForceReleaseFlag)
				if( aKeyStatus.depth <= 0 )
					break;
				if( !aKeyStatus.pressed )
				{// Key has yet to be pressed in the first place
					// Abort queue loop and wait for it to be pressed first,
					// unless this is a past-due event, in which case just
					// forget ever wanted the key pressed in the first place
					if( !taskIsPastDue )
					{
						sTracker.queuePauseTime =
							max(sTracker.queuePauseTime, 1);
						sTracker.allowFastTasksDuringQueuePause = false;
						aTaskResult = eResult_Incomplete;
					}
					else
					{
						--aKeyStatus.depth;
					}
					break;
				}
				// Key has been pressed, and should release even if past due
				// Attempt to release now and move on to next queue item
				// If can't, set releasing it as the queued key event
				if( !tryQuickReleaseHeldKey(aCmd.vKey, aKeyStatus) )
				{
					aKeyStatus.depth = 0;
					aKeyStatus.pressed = false;
					sTracker.nextQueuedKey = u16(aCmd.vKey | kVKeyReleaseFlag);
				}
			}
			break;
		case eCmdType_TapKey:
			if( !outputModeAllowsKeyPress(aCmd.vKey) )
			{
				if( aCurrTask.queuedTime > sTracker.lastLostFocusTime )
					TargetApp::tryFocusOnTargetWindow();
				sTracker.queuePauseTime = max(sTracker.queuePauseTime, 1);
				sTracker.allowFastTasksDuringQueuePause = false;
				aTaskResult = eResult_Incomplete;
			}
			else if( !taskIsPastDue )
			{
				sTracker.nextQueuedKey = aCmd.vKey;
			}
			break;
		case eCmdType_VKeySequence:
			if( sTracker.outputMode == eOutputMode_MouseOnly )
			{
				if( aCurrTask.queuedTime > sTracker.lastLostFocusTime )
					TargetApp::tryFocusOnTargetWindow();
				if( aTaskProgress == 0 )
				{// Delay start to re-focus (otherwise will abort in-process)
					sTracker.queuePauseTime = max(sTracker.queuePauseTime, 1);
					aTaskResult = eResult_Incomplete;
				}
			}
			else
			{
				if( !taskIsPastDue )
				{
					aTaskResult = popNextKey(
						InputMap::cmdVKeySeq(aCmd),
						aTaskProgress);
				}
			}
			break;
		case eCmdType_ChatBoxString:
			if( sTracker.outputMode == eOutputMode_MouseOnly )
			{
				if( aCurrTask.queuedTime > sTracker.lastLostFocusTime )
					TargetApp::tryFocusOnTargetWindow();
				if( aTaskProgress == 0 )
				{// Delay start to re-focus (otherwise will abort in-process)
					sTracker.queuePauseTime = max(sTracker.queuePauseTime, 1);
					aTaskResult = eResult_Incomplete;
				}
			}
			else
			{
				if( !taskIsPastDue )
				{
					aTaskResult = popNextStringChar(
						InputMap::cmdString(aCmd),
						aTaskProgress);
					if( aTaskResult == eResult_TaskCompleted &&
						aCurrTask.cmd.type == eCmdType_TriggerKeyBind )
					{
						signalKeyBindUsed(aCurrTask.cmd);
					}
				}
			}
			break;
		case eCmdType_MoveMouseToHotspot:
		case eCmdType_MouseClickAtHotspot:
		case eCmdType_RightClickAtHotspot:
		case eCmdType_MoveMouseToMenuItem:
		case eCmdType_MoveMouseToOffset:
			if( sTracker.mouseJumpRequested && !sTracker.mouseJumpInterpolate )
			{// An instant-jump has already been requested
				if( !taskIsPastDue &&
					!sTracker.mouseJumpAttempted &&
					(sTracker.mouseJumpToMode == eMouseMode_Cursor ||
					 sTracker.mouseJumpToMode == eMouseMode_PostMoveTo ||
					 sTracker.mouseJumpToMode == eMouseMode_PostJump) )
				{// Override its destination
					sTracker.mouseJumpDest = aCmd.pos;
					sTracker.mouseJumpToMode = eMouseMode_PostMoveTo;
					DBG_ASSERT(sTracker.nextQueuedKey == 0);
					if( aCmd.type == eCmdType_RightClickAtHotspot )
						sTracker.nextQueuedKey = VK_RBUTTON;
					else if( aCmd.type == eCmdType_MouseClickAtHotspot )
						sTracker.nextQueuedKey = VK_LBUTTON;
				}
				else
				{// Wait until it is done first
					sTracker.queuePauseTime = max(sTracker.queuePauseTime, 1);
					sTracker.allowFastTasksDuringQueuePause = false;
					aTaskResult = eResult_Incomplete;
				}
			}
			else if( !taskIsPastDue )
			{// Start or re-direct an interpolated mouse move
				sTracker.mouseInterpolateRestart =
					sTracker.mouseInterpolateRestart ||
					!sTracker.mouseJumpInterpolate ||
					!sTracker.mouseJumpRequested ||
					sTracker.mouseJumpDest.x != aCmd.pos.x ||
					sTracker.mouseJumpDest.y != aCmd.pos.y;
				sTracker.mouseJumpDest = aCmd.pos;
				sTracker.mouseAllowMidJumpControl =
					(aCmd.type == eCmdType_MoveMouseToHotspot ||
					 aCmd.type == eCmdType_MoveMouseToOffset) &&
					(sTracker.mouseMode == eMouseMode_Cursor ||
					 sTracker.mouseMode == eMouseMode_PostMoveTo ||
					 sTracker.mouseMode == eMouseMode_PostJump);
				if( aCmd.type == eCmdType_RightClickAtHotspot )
					sTracker.nextQueuedKey = VK_RBUTTON;
				else if( aCmd.type == eCmdType_MouseClickAtHotspot )
					sTracker.nextQueuedKey = VK_LBUTTON;
				sTracker.mouseJumpRequested = true;
				sTracker.mouseJumpAttempted = false;
				sTracker.mouseJumpVerified = false;
				sTracker.mouseJumpInterpolate = true;
				sTracker.mouseJumpToMode = eMouseMode_PostMoveTo;
			}
			break;
		case eCmdType_MouseWheel:
			if( aCmd.mouseWheelMotionType == eMouseWheelMotion_Jump &&
				aCmd.count >= 1 &&
				(aCmd.dir == eCmdDir_Up || aCmd.dir == eCmdDir_Down) )
			{
				if( sTracker.mouseJumpRequested )
				{// Finish mouse jump first
					sTracker.queuePauseTime =
						max(sTracker.queuePauseTime, 1);
					sTracker.allowFastTasksDuringQueuePause = false;
					aTaskResult = eResult_Incomplete;
				}
				else if( !taskIsPastDue )
				{
					Input anInput;
					anInput.type = INPUT_MOUSE;
					anInput.mi.mouseData = aCmd.dir == eCmdDir_Down
						? DWORD(-WHEEL_DELTA) : WHEEL_DELTA;
					anInput.mi.dwFlags = MOUSEEVENTF_WHEEL;
					sTracker.inputs.push_back(anInput);
					if( ++aTaskProgress < aCmd.count )
						aTaskResult = eResult_Incomplete;
					sTracker.queuePauseTime = max(sTracker.queuePauseTime,
						kConfig.mouseWheelJumpDelayTimePerStep);
					// Lock mouse movement until next update as well
					sTracker.mouseVelLockedThisFrame = true;
				}
				break;
			}
			// fall through
		default:
			DBG_ASSERT(false && "Command type should not have been queued!");
			break;
		}
		// If task completed, pop off queue, otherwise store progress so far
		if( aTaskResult == eResult_TaskCompleted )
			sTracker.queue.pop_front();
		else
			sTracker.queue.setCurrTaskProgress(aTaskProgress);
		// End "chat box active mode" only once finished task ends the loop,
		// or a pause was requested that allows for other tasks to complete.
		if( sTracker.chatBoxActive &&
			(aTaskResult == eResult_TaskCompleted &&
			 (sTracker.nextQueuedKey || sTracker.queue.empty())) ||
			(sTracker.queuePauseTime > 0 &&
			 sTracker.allowFastTasksDuringQueuePause) )
		{
			sTracker.typingChatBoxString = false;
			sTracker.chatBoxActive = false;
		}
	}
	sTracker.longTaskInProgress = sTracker.queue.hasLongTaskInProgress();


	// Process keysWantDown
	// --------------------
	BitArray<0xFF> aDesiredKeysDown; aDesiredKeysDown.reset();
	if( sTracker.mouseMode == eMouseMode_LookTurn &&
		sTracker.keysHeldDown.test(VK_RBUTTON) )
	{// Keep holding right mouse button while eMouseMode_LookTurn is active
		aDesiredKeysDown.set(VK_RBUTTON);
	}
	if( sTracker.mouseMode == eMouseMode_LookOnly &&
		sTracker.keysHeldDown.test(VK_LBUTTON) )
	{// Keep holding left mouse button while eMouseMode_LookOnly is active
		aDesiredKeysDown.set(VK_LBUTTON);
	}
	bool desiredKeysDownContainsNewPress = false;
	bool heldKeyUsingNextQueuedkey = false;
	bool readyForIdleModKeys =
		!sTracker.nextQueuedKey &&
		!sTracker.longTaskInProgress;
	int aPressedKeysDesiredMods = 0;
	for(KeysWantDownMap::iterator itr =
		sTracker.keysWantDown.begin(), next_itr = itr;
		itr != sTracker.keysWantDown.end(); itr = next_itr)
	{
		++next_itr;
		const int aVKey = itr->first;
		const int aBaseVKey = aVKey & kVKeyMask;
		const int aVKeyModFlags = aVKey & kVKeyModsMask;
		const bool beenPressed = itr->second.pressed;

		if( itr->second.depth <= 0 )
		{// Doesn't want to be pressed any more
			itr->second.pressed = false;
			// If not queued either, can erase from tracking map
			if( itr->second.queued <= 0 )
				next_itr = sTracker.keysWantDown.erase(itr);
			continue;
		}

		if( (aBaseVKey == VK_LBUTTON || aBaseVKey == VK_RBUTTON) &&
			(sTracker.mouseMode == eMouseMode_Hide || // no clicks during hide
			 // No clicks when trying to exit a mouse look mode
			 ((sTracker.mouseMode == eMouseMode_LookTurn ||
		       sTracker.mouseMode == eMouseMode_LookOnly) &&
			  (sTracker.mouseModeExpected == eMouseMode_Cursor ||
			   sTracker.mouseModeExpected == eMouseMode_Hide)) ||
			 // No clicks when about to jump unless allow mid-jump control
			 (!sTracker.mouseAllowMidJumpControl &&
			  (sTracker.mouseJumpRequested ||
			   sTracker.mouseMode == eMouseMode_PostMoveTo ||
			   sTracker.mouseMode == eMouseMode_PostJump ||
			   sTracker.mouseMode == eMouseMode_JumpClicked))) )
		{// Mouse not in a state where can start holding a mouse button
			readyForIdleModKeys = false;
			continue;
		}

		const bool baseKeyHeld = sTracker.keysHeldDown.test(aBaseVKey);
		if( beenPressed && baseKeyHeld )
		{// Already been pressed and base key still held - just keep holding
			aDesiredKeysDown.set(aBaseVKey);
			aPressedKeysDesiredMods |= aVKeyModFlags;
			if( aVKeyModFlags &&
				(sTracker.nextQueuedKey & kVKeyReleaseFlag) &&
				(sTracker.nextQueuedKey & kVKeyMask) == aBaseVKey )
			{// Going to release base key, can keep mod keys down until then
				sTracker.nextQueuedKey |= aVKeyModFlags;
			}
			continue;
		}

		if( !outputModeAllowsKeyPress(aVKey) )
			continue;

		// Check if mod keys needed are already held plus that any
		// nextQueuedKey, if there is one, won't change them.
		const bool correctModKeysHeld =
			requiredModKeysAreAlreadyHeld(aVKey) &&
			(sTracker.nextQueuedKey == 0 ||
			 (sTracker.nextQueuedKey & kVKeyModsMask) == aVKeyModFlags);

		if( correctModKeysHeld && !baseKeyHeld )
		{// Conditions allow pressing (or re-pressing) this key
			aDesiredKeysDown.set(VK_SHIFT, !!(aVKey & kVKeyShiftFlag));
			aDesiredKeysDown.set(VK_CONTROL, !!(aVKey & kVKeyCtrlFlag));
			aDesiredKeysDown.set(VK_MENU, !!(aVKey & kVKeyAltFlag));
			aDesiredKeysDown.set(VK_LWIN, !!(aVKey & kVKeyWinFlag));
			aDesiredKeysDown.set(aBaseVKey);
			desiredKeysDownContainsNewPress = true;
			readyForIdleModKeys = false;
			continue;
		}

		// Needs a change in mod keys, or to be released from a tap first,
		// which can be accomplished by taking over nextQueuedKey sometimes.

		// Only one held key should "borrow" nextQueuedKey per update
		if( heldKeyUsingNextQueuedkey )
			continue;

		// Only do this for changing mode keys if no other held keys are being
		// newly pressed, since they may need mod keys to be in current state.
		if( !correctModKeysHeld && desiredKeysDownContainsNewPress )
			continue;

		// Only take over an active nextQueuedKey for initial press
		if( beenPressed && sTracker.nextQueuedKey != 0 )
			continue;

		// Backup current nextQueuedKey (if any) and use it for this held key
		DBG_ASSERT(!sTracker.chatBoxActive);
		sTracker.backupQueuedKey = sTracker.nextQueuedKey;
		sTracker.nextQueuedKey = dropTo<u16>(aVKey | kVKeyHoldFlag);
		heldKeyUsingNextQueuedkey = true;
		readyForIdleModKeys = false;
	}

	// If nothing queued or needs to be newly pressed, hold down any
	// modifier keys that any combo-keys wanted held down, as well as
	// any modifier keys assigned directly using kVKeyModKeyOnlyBase.
	// Don't do this while in the middle of a key sequence or string though.
	if( readyForIdleModKeys )
	{
		aDesiredKeysDown.set(VK_SHIFT,
			!!(aPressedKeysDesiredMods& kVKeyShiftFlag));
		aDesiredKeysDown.set(VK_CONTROL,
			!!(aPressedKeysDesiredMods& kVKeyCtrlFlag));
		aDesiredKeysDown.set(VK_MENU,
			!!(aPressedKeysDesiredMods& kVKeyAltFlag));
		// Not for Windows key though since that could bring up Start menu
	}


	// Prepare for queued event (mouse jump and/or nextQueuedKey)
	// ----------------------------------------------------------
	bool readyForQueuedKey = sTracker.nextQueuedKey != 0;
	bool readyForMouseJump = sTracker.mouseJumpRequested;
	if( readyForMouseJump )
	{
		if( (sTracker.mouseJumpToMode == eMouseMode_PostMoveTo ||
			 sTracker.mouseJumpToMode == eMouseMode_PostJump) &&
			!readyForQueuedKey &&
			!sTracker.queue.mouseJumpQueued() &&
			(hiddenCursorMode(sTracker.mouseMode) ||
			 hiddenCursorMode(sTracker.mouseModeRequested)) )
		{// Update cursor pos to return to later rather than actually jumping
			HotspotMap::setLastCursorPos(sTracker.mouseJumpDest, true);
			readyForMouseJump = sTracker.mouseJumpRequested = false;
		}
		else if( !sTracker.mouseAllowMidJumpControl )
		{
			aDesiredKeysDown.reset(VK_LBUTTON);
			aDesiredKeysDown.reset(VK_MBUTTON);
			aDesiredKeysDown.reset(VK_RBUTTON);
			if( sTracker.keysHeldDown.test(VK_LBUTTON) ||
				sTracker.keysHeldDown.test(VK_MBUTTON) ||
				sTracker.keysHeldDown.test(VK_RBUTTON) )
			{
				readyForMouseJump = false;
			}
		}
		if( gAppRunTime < sTracker.mouseJumpAllowedTime )
			readyForMouseJump = false;
	}
	if( readyForQueuedKey )
	{
		const int aVKey = sTracker.nextQueuedKey;
		const int aBaseVKey = aVKey & kVKeyMask;
		DBG_ASSERT(aBaseVKey != 0); // otherwise somehow got flags but no key!
		const bool press = !(aVKey & kVKeyReleaseFlag);
		const bool hold = !!(aVKey & kVKeyHoldFlag);
		const bool forced = !press && hold;
		if( press && !outputModeAllowsKeyPress(aVKey) )
		{
			// Current output mode does not allow pressing this key now
			readyForQueuedKey = false;
			sTracker.nextQueuedKey = 0;
		}
		else
		{
			// Make sure desired modifier keys match those of the queued key
			aDesiredKeysDown.set(VK_SHIFT, !!(aVKey & kVKeyShiftFlag));
			aDesiredKeysDown.set(VK_CONTROL, !!(aVKey & kVKeyCtrlFlag));
			aDesiredKeysDown.set(VK_MENU, !!(aVKey & kVKeyAltFlag));
			aDesiredKeysDown.set(VK_LWIN, !!(aVKey & kVKeyWinFlag));
			// Only send the key if related keys are already in correct state
			// Otherwise, need to wait until other keys are ready next frame
			readyForQueuedKey =
				requiredModKeysAreAlreadyHeld(sTracker.nextQueuedKey);
			// Make sure base key is in opposite of desired pressed state
			if( !forced )
			{
				aDesiredKeysDown.set(aBaseVKey, !press);
				if( sTracker.keysHeldDown.test(aBaseVKey) == press )
					readyForQueuedKey = false;
			}
		}
		// Extra rules may apply for mouse buttons being initially clicked
		if( (aBaseVKey == VK_LBUTTON || aBaseVKey == VK_RBUTTON) && press )
		{
			if( !hold && !sTracker.mouseJumpRequested &&
				!(aVKey & kVKeyForMouseLookFlag) &&
				hiddenCursorMode(sTracker.mouseMode) )
			{// In hiding spot or hidden via mouselook
				// Need to restore normal cursor pos before the click
				sTracker.mouseJumpDest = WindowManager::hotspotToOverlayPos(
					HotspotMap::getHotspot(eSpecialHotspot_LastCursorPos));
				sTracker.mouseJumpToMode = eMouseMode_Cursor;
				sTracker.mouseJumpRequested = true;
				sTracker.mouseJumpInterpolate = false;
				sTracker.mouseAllowMidJumpControl = false;
				readyForQueuedKey = false;
			}
			if( sTracker.mouseJumpRequested &&
				!(aVKey & kVKeyForMouseLookFlag) &&
				hiddenCursorMode(sTracker.mouseJumpToMode) )
			{// Attempting to hide - abort and let click through first
				sTracker.mouseJumpRequested = false;
				readyForMouseJump = false;
			}
			if( sTracker.mouseJumpRequested )
			{// Wait until jump finishes before allowing a mouse click
				readyForQueuedKey = false;
			}
		}
	}
	/*
		Note that the above logic allows shift/ctrl/alt to be force-released
		temporarily to allow other keys to be pressed that do not want those
		modifiers, even when they are supposed to be held down by a button.
		The assumption is that target applications only check the modifier
		keys at the point a keyboard key is initially pressed, or at press and
		release time in the case of mouse buttons. If this turns out not to
		be the case then the logic can change to just not allow any keys to
		be pressed that don't align with the current modifiers being held down,
		but this will obviously make the controls feel less responsive.
	*/


	// Apply normal mouse motion
	// -------------------------
	offsetMousePos();
	if( !sTracker.queue.mouseJumpQueued() &&
		!sTracker.mouseJumpRequested &&
		sTracker.mouseMode == eMouseMode_Cursor &&
		sTracker.mouseModeRequested == eMouseMode_Cursor &&
		!sTracker.keysHeldDown.test(VK_LBUTTON) &&
		!sTracker.keysHeldDown.test(VK_RBUTTON) &&
		sTracker.outputMode != eOutputMode_None )
	{// Track cursor position changes in cursor mode when not jumping
		// Also avoid while holding down LMB or RMB because in some games that
		// causes the cursor to automatically jump to center-screen briefly
		// even for quick clicks (just in case user starts mouse-look mode)
		HotspotMap::setLastCursorPos(WindowManager::mouseToOverlayPos(), true);
	}
	// Return speed from digital mouse acceleration back to 0 over time
	sTracker.mouseDigitalVel = max(0,
		sTracker.mouseDigitalVel -
		kConfig.mouseDPadAccel * 3 * gAppFrameTime);
	// Decay leftover unapplied velocity over time to prevent large jumps
	// KNOWN: Only decays down to 7 and doesn't take gAppFrameTime into account!
	sTracker.mouseVelX -= sTracker.mouseVelX / 8;
	sTracker.mouseVelY -= sTracker.mouseVelY / 8;


	// Sync actual keys held to desired state
	// --------------------------------------
	for(int aVKey = sTracker.keysHeldDown.firstSetBit();
		aVKey < sTracker.keysHeldDown.size();
		aVKey = sTracker.keysHeldDown.nextSetBit(aVKey+1))
	{
		if( !aDesiredKeysDown.test(aVKey) )
			setKeyDown(aVKey, false);
	}
	const int aModKeysHeldAsFlags = modKeysHeldAsFlags();
	for(int aVKey = aDesiredKeysDown.firstSetBit();
		aVKey < aDesiredKeysDown.size();
		aVKey = aDesiredKeysDown.nextSetBit(aVKey+1))
	{
		if( !sTracker.keysHeldDown.test(aVKey) &&
			setKeyDown(aVKey, true) == eResult_Ok )
		{
			const u16 aKeyJustPressed =
				u16((aVKey & 0xFFFF) | aModKeysHeldAsFlags);
			KeysWantDownMap::iterator itr =
				sTracker.keysWantDown.find(aKeyJustPressed);
			if( itr != sTracker.keysWantDown.end() )
				itr->second.pressed = true;
		}
	}


	// Jump mouse cursor if requested
	// ------------------------------
	if( readyForMouseJump )
	{
		if( sTracker.mouseJumpInterpolate )
			trailMouseToPos(sTracker.mouseJumpDest);
		else
			jumpMouseToPos(sTracker.mouseJumpDest);
		// .mouseJumpRequested flag will be cleared once verified next update
	}


	// Send queued key
	// ---------------
	if( readyForQueuedKey )
	{
		int aVKey = sTracker.nextQueuedKey & (kVKeyMask | kVKeyModsMask);
		int aVKeyBase = aVKey & kVKeyMask;
		const bool wantRelease = !!(sTracker.nextQueuedKey & kVKeyReleaseFlag);

		if( aVKeyBase == kVkeyCancelMove )
		{
			DBG_ASSERT(wantRelease);
			if( forceReleaseAllMoveKeys() )
				sTracker.nextQueuedKey = 0;
		}
		else if( setKeyDown(aVKeyBase, !wantRelease) == eResult_Ok )
		{
			const bool wantHold = !!(sTracker.nextQueuedKey & kVKeyHoldFlag);
			const bool wantStartMouseLook =
				!!(sTracker.nextQueuedKey & kVKeyForMouseLookFlag);
			sTracker.nextQueuedKey = 0;
			if( wantRelease )
			{
				if( wantHold ) // + wantRelease = kVKeyForceReleaseFlag
				{// Stop holding this key and any combo-keys with same base
					for(KeysWantDownMap::iterator itr =
						sTracker.keysWantDown.begin();
						itr != sTracker.keysWantDown.end(); ++itr)
					{
						if( (itr->first & kVKeyMask) == aVKeyBase )
						{
							itr->second.depth = 0;
							itr->second.pressed = false;
						}
					}
				}
			}
			else if( wantHold )
			{// Flag key as having been pressed
				KeysWantDownMap::iterator itr =
					sTracker.keysWantDown.find(dropTo<u16>(aVKey));
				if( itr != sTracker.keysWantDown.end() )
					itr->second.pressed = true;
				if( wantStartMouseLook )
					startMouseLookMode(aVKeyBase);
			}
			else if( isMouseButton(aVKeyBase) )
			{// Mouse button that wanted to be "clicked" once in a sequence
				// Should release the mouse button for next queued key action
				sTracker.nextQueuedKey = dropTo<u16>(aVKey | kVKeyReleaseFlag);
				// Instant jumps with immediate click after become JumpClicked
				// (which will have the mouse jump back to its previous pos)
				if( sTracker.mouseMode == eMouseMode_PostJump )
					setCurrentMouseMode(eMouseMode_JumpClicked);
			}
		}
	}
	if( heldKeyUsingNextQueuedkey )
		sTracker.nextQueuedKey = 0;


	// Release force character stop mode
	// ---------------------------------
	if( sTracker.charMoveForceStopped )
	{
		if( sTracker.charMoveRequestedThisUpdate )
			sTracker.charMoveRequestedThisUpdate = false;
		else
			sTracker.charMoveForceStopped = false;
	}

	// Dispatch input to system
	// ------------------------
	flushInputVector();
}


void sendCommand(const Command& theCommand)
{
	switch(theCommand.type)
	{
	case eCmdType_MoveMouseToHotspot:
	case eCmdType_MouseClickAtHotspot:
	case eCmdType_RightClickAtHotspot:
	case eCmdType_MoveMouseToMenuItem:
	case eCmdType_MoveMouseToOffset:
	case eCmdType_HotspotSelect:
		// Need to process hotpsot destination before queueing these
		queueMoveMouseTo(theCommand);
		break;
	default:
		// Try to execute command right now if possible,
		// otherwise add it to the queue
		if( !tryQuickSendKeyCommand(theCommand) )
			sTracker.queue.push_back(theCommand);
		break;
	}
}


void setMouseMode(EMouseMode theMouseMode)
{
	DBG_ASSERT(theMouseMode <= eMouseMode_Hide);
	if( theMouseMode != sTracker.mouseModeRequested )
		sTracker.mouseModeRequested = theMouseMode;
	if( theMouseMode == eMouseMode_Default )
	{
		sTracker.mouseModeExpected = eMouseMode_Cursor;
	}
	else if( theMouseMode == eMouseMode_LookTurn &&
			 sTracker.mouseMode == eMouseMode_LookOnly )
	{
		sTracker.mouseModeExpected = eMouseMode_SwapToTurn;
	}
	else if( theMouseMode == eMouseMode_LookOnly &&
			 sTracker.mouseMode == eMouseMode_LookTurn )
	{
		sTracker.mouseModeExpected = eMouseMode_SwapToLook;
	}
	else
	{
		sTracker.mouseModeExpected = theMouseMode;
	}
	if( sTracker.mouseModeExpected != eMouseMode_Cursor )
		gHotspotsGuideMode = eHotspotGuideMode_Disabled;
}


void moveMouse(int dx, int dy, int lookX, bool digital)
{
	static double sMagnitudeAccelFactor = 0;
	static double sPrevMagnitude = 0;
	static int sMouseXSubPixel = 0;
	static int sMouseYSubPixel = 0;

	const EMouseMode kMouseSpeedMode =
		sTracker.mouseJumpRequested
			? sTracker.mouseModeRequested
			: sTracker.mouseMode;
	const bool kForMouseLook =
		kMouseSpeedMode == eMouseMode_LookOnly ||
		kMouseSpeedMode == eMouseMode_LookTurn ||
		kMouseSpeedMode == eMouseMode_LookReady;

	// Get magnitude of desired mouse motion in 0 to 1.0 range
	double aMagnitude = std::sqrt(double(dx) * dx + dy * dy) / 255.0;

	// Apply deadzone and saturation to magnitude
	const double kDeadZone = kForMouseLook
		? kConfig.mouseLookDeadzone : kConfig.cursorDeadzone;
	if( aMagnitude <= kDeadZone )
	{
		sMagnitudeAccelFactor = dx = dy = 0;
	}
	else
	{
		aMagnitude -= kDeadZone;
		const double kRange = kForMouseLook
			? kConfig.mouseLookRange : kConfig.cursorRange;
		aMagnitude = min(aMagnitude / kRange, 1.0);

		// Apply adjustments to allow for low-speed fine control
		if( digital && kConfig.mouseDPadAccel )
		{// Apply acceleration to magnitude
			sTracker.mouseDigitalVel = min<int>(
				kMouseMaxAccelVel,
				sTracker.mouseDigitalVel +
					kConfig.mouseDPadAccel * 4 * gAppFrameTime);
			aMagnitude *= double(sTracker.mouseDigitalVel) / kMouseMaxAccelVel;
		}
		else if( aMagnitude < 1.0 )
		{// Apply response curve
			const double kCurve = kForMouseLook
				? kConfig.mouseLookCurve : kConfig.cursorCurve;
			aMagnitude = std::pow(aMagnitude, kCurve);
		}

		// Get angle of desired mouse motion
		const double anAngle = atan2(double(dy), double(dx));

		// Apply acceleration and braking when moving a cursor by pressing
		// fully on analog stick in order to help prevent over-shooting target
		if( !digital &&
			((!kForMouseLook && kConfig.cursorAccel != 0) ||
			 (kForMouseLook && kConfig.mouseLookAccel != 0)) )
		{
			// Apply braking only for cursor movement
			if( !kForMouseLook )
			{
				const double kHighMagBrakeThreshold = 0.0033 * gAppFrameTime;
				const double anOldMagnitude = aMagnitude;
				// Stop immediately on sudden decrease in magnitude
				// Assumption is destination has been reached and should avoid
				// "drifting" past it due to time taken for stick to re-center
				if( aMagnitude < sPrevMagnitude - kHighMagBrakeThreshold )
					aMagnitude = 0;
				sPrevMagnitude = anOldMagnitude;
			}

			// Restart acceleration during and right after mouse jumps
			// (unless allowing movement during jump anyway)
			if( sTracker.mouseJumpRequested &&
				(!sTracker.mouseJumpInterpolate ||
				 !sTracker.mouseAllowMidJumpControl) )
			{
				sMagnitudeAccelFactor = 0;
			}

			const double kHighMagThreshold = 0.5;
			sMagnitudeAccelFactor += gAppFrameTime *
				(kForMouseLook ?
					kConfig.mouseLookAccel : kConfig.cursorAccel);
			sMagnitudeAccelFactor = min(sMagnitudeAccelFactor, aMagnitude);
			// Only clamp to acceleration at high magnitudes
			if( aMagnitude > kHighMagThreshold )
			{
				aMagnitude = min(aMagnitude, sMagnitudeAccelFactor);
				aMagnitude = max(aMagnitude, kHighMagThreshold);
			}
		}

		// Convert back into integer dx & dy w/ 32,768 range
		dx = int(32768.0 * aMagnitude * cos(anAngle));
		dy = int(32768.0 * aMagnitude * sin(anAngle));

		// Apply speed setting
		const int kCursorXSpeed = kForMouseLook
			? kConfig.mouseLookXSpeed : kConfig.cursorXSpeed;
		dx = dx * kCursorXSpeed / kMouseMaxSpeed * gAppFrameTime;
		const int kCursorYSpeed = kForMouseLook
			? kConfig.mouseLookYSpeed : kConfig.cursorYSpeed;
		dy = dy * kCursorYSpeed / kMouseMaxSpeed * gAppFrameTime;
	}

	// Fire signals related to user intended mouse movement or not
	// (this does not include lookX since that's more "automatic" movement)
	if( sTracker.manualMouseMoveRequested && !dx && !dy )
	{
		sTracker.manualMouseMoveRequested = false;
		gFiredSignals.set(InputMap::keyBindSignalID(eSpecialKey_MouseStop));
	}
	else if( !sTracker.manualMouseMoveRequested && (dx || dy) )
	{
		sTracker.manualMouseMoveRequested = true;
		gFiredSignals.set(InputMap::keyBindSignalID(eSpecialKey_MouseMove));
	}

	// Add lookX to dx in mouselook modes while moving
	if( kConfig.moveLookSpeed && lookX != 0 && 
		sTracker.moveKeysHeld.any() &&
		(kMouseSpeedMode == eMouseMode_LookTurn ||
		 kMouseSpeedMode == eMouseMode_LookReady) )
	{
		aMagnitude = abs(lookX) / 255.0;
		if( aMagnitude > kConfig.moveLookDeadzone )
		{
			aMagnitude -= kConfig.moveLookDeadzone;
			aMagnitude = min(aMagnitude / kConfig.moveLookRange, 1.0);
			lookX = int(32768.0 * (lookX < 0 ? -aMagnitude : aMagnitude));
			lookX = lookX * kConfig.moveLookSpeed;
			lookX = lookX / kMouseMaxSpeed * gAppFrameTime;
			dx += lookX;
		}
	}

	// Possibly track and re-apply potentially chopped-off sub-pixel motion
	// Sign of result of operator%() w/ negative dividend may differ by
	// compiler, hence the extra sign checks in this section
	if( kForMouseLook || (dx && abs(dx) < kMouseToPixelDivisor) )
	{
		dx += sMouseXSubPixel;
		if( dx < 0 )
			sMouseXSubPixel = -((-dx) % kMouseToPixelDivisor);
		else
			sMouseXSubPixel = dx % kMouseToPixelDivisor;
	}
	else
	{
		sMouseXSubPixel = 0;
	}

	if( kForMouseLook || (dy && abs(dy) < kMouseToPixelDivisor) )
	{
		dy += sMouseYSubPixel;
		if( dy < 0 )
			sMouseYSubPixel = -((-dy) % kMouseToPixelDivisor);
		else
			sMouseYSubPixel = dy % kMouseToPixelDivisor;
	}
	else
	{
		sMouseYSubPixel = 0;
	}

	// Convert to pixel values (truncate sub-pixel values)
	sTracker.mouseVelX += dx / kMouseToPixelDivisor;
	sTracker.mouseVelY += dy / kMouseToPixelDivisor;
}


void scrollMouseWheel(int dy, bool digital, bool stepped)
{
	// Get magnitude of desired mouse motion in 0 to 1.0 range
	double aMagnitude = abs(dy) / 255.0;

	// Apply deadzone and saturation to dy
	if( aMagnitude <= kConfig.mouseWheelDeadzone )
		return;
	aMagnitude -= kConfig.mouseWheelDeadzone;
	aMagnitude = min(aMagnitude / kConfig.mouseWheelRange, 1.0);

	// Apply adjustments to allow for low-speed fine control
	if( digital && kConfig.mouseDPadAccel )
	{// Apply acceleration to magnitude
		sTracker.mouseDigitalVel = min<int>(
			kMouseMaxAccelVel,
			sTracker.mouseDigitalVel +
				kConfig.mouseDPadAccel * 4 * gAppFrameTime);
		aMagnitude *= double(sTracker.mouseDigitalVel) / kMouseMaxAccelVel;
	}

	// Convert back into integer dy w/ 32,768 range
	dy = dy < 0 ? int(-32768.0 * aMagnitude) : int(32768.0 * aMagnitude);

	// Apply speed setting
	dy = dy * kConfig.mouseWheelSpeed / kMouseMaxSpeed * gAppFrameTime;

	// Use same logic as shiftMouseCursor() for fractional speeds
	static int sMouseWheelSubPixel = 0;
	dy += sMouseWheelSubPixel;
	if( dy < 0 )
		sMouseWheelSubPixel = -((-dy) % kMouseToPixelDivisor);
	else
		sMouseWheelSubPixel = dy % kMouseToPixelDivisor;
	dy = dy / kMouseToPixelDivisor;
	if( !dy )
		return;

	if( stepped )
	{
		// Most apps won't allow any more than one mickey per frame if they
		// don't work with smoothed wheel movement
		dy = clamp(dy, -WHEEL_DELTA, WHEEL_DELTA);
		static int sMouseWheelDeltaAcc = 0;
		sMouseWheelDeltaAcc += dy;
		// If requested move less than one mickey, just store and apply later
		if( abs(sMouseWheelDeltaAcc) < WHEEL_DELTA )
			return;
		dy = sMouseWheelDeltaAcc < 0 ? -WHEEL_DELTA : WHEEL_DELTA;
		sMouseWheelDeltaAcc -= dy;
	}

	// Send the mouse wheel movement to the OS now
	// (no need to queue as shouldn't interfere with anything else)
	Input anInput;
	anInput.type = INPUT_MOUSE;
	anInput.mi.mouseData = DWORD(-dy);
	anInput.mi.dwFlags = MOUSEEVENTF_WHEEL;
	sTracker.inputs.push_back(anInput);
}


void moveCharacter(int move, int turn, int strafe, bool autoRun, bool lock)
{
	// Treat as 2 virtual analog sticks initially,
	// one for MoveTurn and one for MoveStrafe

	// Get magnitude of MoveTurn motion in 0 to 1.0 range
	double aMagnitude = std::sqrt(double(turn) * turn + move * move) / 255.0;
	// Get angle of desired MoveTurn motion (right=0, left=pi, up=+, down=-)
	const double aTurnAngle = atan2(double(move), double(turn));
	// Check if MoveTurn should apply
	const bool applyMoveTurn = aMagnitude > kConfig.moveDeadzone;

	// Get magnitude of MoveStrafe motion in 0 to 1.0 range
	aMagnitude = std::sqrt(double(strafe) * strafe + move * move) / 255.0;
	// Get angle of desired MoveStrafe motion (right=0, left=pi, up=+, down=-)
	const double aStrafeAngle = atan2(double(move), double(strafe));
	// Check if MoveStrafe should apply
	const bool applyMoveStrafe = aMagnitude > kConfig.moveDeadzone;

	// Apply move straight bias setting
	const double kXRange = M_PI * min(0.375,
		0.125 + (0.5 * (1.0 - kConfig.moveStraightBias)));
	const double kYRange = M_PI * min(0.375,
		0.125 + (0.5 * kConfig.moveStraightBias));

	// Calculate which movement actions, if any, should now apply
	enum EMoveKey
	{
		eMoveKey_F = eSpecialKey_MoveF - eSpecialKey_FirstMove,
		eMoveKey_B = eSpecialKey_MoveB - eSpecialKey_FirstMove,
		eMoveKey_TL = eSpecialKey_TurnL - eSpecialKey_FirstMove,
		eMoveKey_TR = eSpecialKey_TurnR - eSpecialKey_FirstMove,
		eMoveKey_SL = eSpecialKey_StrafeL - eSpecialKey_FirstMove,
		eMoveKey_SR = eSpecialKey_StrafeR - eSpecialKey_FirstMove,
		eMoveKey_Num = eSpecialKey_MoveNum,
	};
	BitArray<eMoveKey_Num> moveKeysWantDown;
	moveKeysWantDown.reset();
	moveKeysWantDown.set(eMoveKey_TL,
		applyMoveTurn &&
			(aTurnAngle < -(M_PI - kXRange) ||
			 aTurnAngle > M_PI - kXRange));

	moveKeysWantDown.set(eMoveKey_TR,
		applyMoveTurn && aTurnAngle > -kXRange && aTurnAngle < kXRange);

	moveKeysWantDown.set(eMoveKey_SL,
		applyMoveStrafe &&
			(aStrafeAngle < -(M_PI - kXRange) ||
			 aStrafeAngle > M_PI - kXRange));

	moveKeysWantDown.set(eMoveKey_SR,
		applyMoveStrafe && aStrafeAngle > -kXRange && aStrafeAngle < kXRange);

	// For move forward/back, use the virtual stick that had the greatest X
	// motion in order to make sure a proper circular deadzone is used.
	moveKeysWantDown.set(
		eMoveKey_F,
		(applyMoveTurn && abs(turn) >= abs(strafe) &&
			aTurnAngle > M_PI * 0.5 - kYRange &&
			aTurnAngle < M_PI * 0.5 + kYRange) ||
		(applyMoveStrafe && abs(strafe) >= abs(turn) &&
			aStrafeAngle > M_PI * 0.5 - kYRange &&
			aStrafeAngle < M_PI * 0.5 + kYRange));

	moveKeysWantDown.set(
		eMoveKey_B,
		(applyMoveTurn && abs(turn) >= abs(strafe) &&
			aTurnAngle < -M_PI * 0.5 + kYRange &&
			aTurnAngle > -M_PI * 0.5 - kYRange) ||
		(applyMoveStrafe && abs(strafe) >= abs(turn) &&
			aStrafeAngle < -M_PI * 0.5 + kYRange &&
			aStrafeAngle > -M_PI * 0.5 - kYRange));

	// Fire signals related to requesting motion starting or stopping
	if( sTracker.manualCharMoveRequested && moveKeysWantDown.none() )
	{
		sTracker.manualCharMoveRequested = false;
		gFiredSignals.set(InputMap::keyBindSignalID(eSpecialKey_MoveStop));
	}
	else if( !sTracker.manualCharMoveRequested && moveKeysWantDown.any() )
	{
		sTracker.manualCharMoveRequested = true;
		gFiredSignals.set(InputMap::keyBindSignalID(eSpecialKey_MoveAny));
	}
	if( sTracker.manualCharStrafeRequested &&
		!moveKeysWantDown.test(eMoveKey_SL) &&
		!moveKeysWantDown.test(eMoveKey_SR) )
	{
		sTracker.manualCharStrafeRequested = false;
	}
	else if( !sTracker.manualCharStrafeRequested &&
			 (moveKeysWantDown.test(eMoveKey_SL) ||
			  moveKeysWantDown.test(eMoveKey_SR)) )
	{
		sTracker.manualCharStrafeRequested = true;
		gFiredSignals.set(InputMap::keyBindSignalID(eSpecialKey_StrafeAny));
	}
	if( sTracker.manualCharTurnRequested &&
		!moveKeysWantDown.test(eMoveKey_TL) &&
		!moveKeysWantDown.test(eMoveKey_TR) )
	{
		sTracker.manualCharTurnRequested = false;
	}
	else if( !sTracker.manualCharTurnRequested &&
			 (moveKeysWantDown.test(eMoveKey_TL) ||
			  moveKeysWantDown.test(eMoveKey_TR)) )
	{
		sTracker.manualCharTurnRequested = true;
		gFiredSignals.set(InputMap::keyBindSignalID(eSpecialKey_TurnAny));
	}

	if( lock )
	{// Send desired movement first, then lock it at end of this function
		sTracker.autoRunMode = eAutoRunMode_Off;
		autoRun = moveKeysWantDown.none();
		sTracker.charMoveForceStopped = false;
	}

	if( sTracker.charMoveForceStopped )
	{
		// Don't let any movement keys press until none are requested
		if( moveKeysWantDown.any() )
		{
			moveKeysWantDown.reset();
			sTracker.charMoveRequestedThisUpdate = true;
		}
	}

	if( autoRun )
	{// Don't necessarily send the auto run key right away...
		sTracker.autoRunMode = eAutoRunMode_Queued;
		autoRun = false;
	}
	switch(sTracker.autoRunMode)
	{
	case eAutoRunMode_Queued:
		// Wait until release forward to begin auto-run
		if( !moveKeysWantDown.test(eMoveKey_F) )
		{
			autoRun = true;
			// Stop holding back so don't cancel it immediately
			moveKeysWantDown.reset(eMoveKey_B);
		}
		break;
	case eAutoRunMode_Started:
		// Prevent forward or back movement until release and press again
		if( !moveKeysWantDown.test(eMoveKey_F) &&
			!moveKeysWantDown.test(eMoveKey_B) )
		{
			sTracker.autoRunMode = eAutoRunMode_Active;
		}
		else
		{
			moveKeysWantDown.reset(eMoveKey_F);
			moveKeysWantDown.reset(eMoveKey_B);
		}
		break;
	case eAutoRunMode_Active:
		// Apply an extra deadzone to back/forward to prevent early cancel
		if( abs(move) < kConfig.cancelAutoRunDeadzone )
		{
			moveKeysWantDown.reset(eMoveKey_F);
			moveKeysWantDown.reset(eMoveKey_B);
		}
		break;
	case eAutoRunMode_HoldingLockX:
		// Wait until release X axis so can cancel by re-press
		if( !moveKeysWantDown.test(eMoveKey_TL) &&
			!moveKeysWantDown.test(eMoveKey_TR) &&
			!moveKeysWantDown.test(eMoveKey_SL) &&
			!moveKeysWantDown.test(eMoveKey_SR) )
		{
			sTracker.autoRunMode = eAutoRunMode_LockedX;
		}
		break;
	case eAutoRunMode_HoldingLockY:
		// Wait until release Y axis so can cancel by re-press
		if( !moveKeysWantDown.test(eMoveKey_F) &&
			!moveKeysWantDown.test(eMoveKey_B) )
		{
			sTracker.autoRunMode = eAutoRunMode_LockedY;
			if( InputMap::keyForSpecialAction(eSpecialKey_AutoRun) &&
				!sTracker.moveKeysHeld.test(eMoveKey_B) )
			{// Switch to auto-run mode for better compatibility w/ chat box
				sTracker.autoRunMode = eAutoRunMode_Active;
				autoRun = true;
			}
		}
		break;
	case eAutoRunMode_HoldingLockXY:
		// Wait until release all movement so can cancel by re-press
		if( moveKeysWantDown.none() )
			sTracker.autoRunMode = eAutoRunMode_LockedXY;
		break;
	case eAutoRunMode_LockedX:
		// Once push X past increased deadzone, stop locked movement
		if( max(abs(turn), abs(strafe)) >= kConfig.cancelAutoRunDeadzone )
			sTracker.autoRunMode = eAutoRunMode_Off;
		break;
	case eAutoRunMode_LockedY:
		// Once push Y past increased deadzone, stop locked movement
		if( abs(move) >= kConfig.cancelAutoRunDeadzone )
			sTracker.autoRunMode = eAutoRunMode_Off;
		break;
	case eAutoRunMode_LockedXY:
		// Once push X or Y past increased deadzone, stop locked movement
		if( max(abs(turn), abs(strafe)) >= kConfig.cancelAutoRunDeadzone )
			sTracker.autoRunMode = eAutoRunMode_Off;
		else if( abs(move) >= kConfig.cancelAutoRunDeadzone )
			sTracker.autoRunMode = eAutoRunMode_Off;
		break;
	}

	// Need to know if using a mouse look mode that converts turning
	// left/right into strafing left/right
	// (every game I know of with RMB mouse look mode does this!)
	const bool useMouseLookMovement =
		sTracker.mouseModeRequested == eMouseMode_LookTurn ||
		sTracker.mouseModeRequested == eMouseMode_LookAuto ||
		sTracker.keysHeldDown.test(VK_RBUTTON);

	if( sTracker.autoRunMode == eAutoRunMode_StartLockX ||
		sTracker.autoRunMode == eAutoRunMode_StartLockXY ||
		sTracker.autoRunMode == eAutoRunMode_HoldingLockXY ||
		sTracker.autoRunMode == eAutoRunMode_HoldingLockXY ||
		sTracker.autoRunMode == eAutoRunMode_LockedX ||
		sTracker.autoRunMode == eAutoRunMode_LockedXY )
	{// Continue using already-held keys for x axis
		if( useMouseLookMovement )
		{
			moveKeysWantDown.set(eMoveKey_TL,
				sTracker.moveKeysHeld.test(eMoveKey_TL));
			moveKeysWantDown.set(eMoveKey_TR,
				sTracker.moveKeysHeld.test(eMoveKey_TR));
		}
		moveKeysWantDown.set(eMoveKey_SL,
			sTracker.moveKeysHeld.test(eMoveKey_SL));
		moveKeysWantDown.set(eMoveKey_SR,
			sTracker.moveKeysHeld.test(eMoveKey_SR));
	}
	if( sTracker.autoRunMode == eAutoRunMode_StartLockY ||
		sTracker.autoRunMode == eAutoRunMode_StartLockXY ||
		sTracker.autoRunMode == eAutoRunMode_HoldingLockY ||
		sTracker.autoRunMode == eAutoRunMode_HoldingLockXY ||
		sTracker.autoRunMode == eAutoRunMode_LockedY ||
		sTracker.autoRunMode == eAutoRunMode_LockedXY )
	{// Continue using already-held keys for y axis
		moveKeysWantDown.set(eMoveKey_F,
			sTracker.moveKeysHeld.test(eMoveKey_F));
		moveKeysWantDown.set(eMoveKey_B,
			sTracker.moveKeysHeld.test(eMoveKey_B));
	}
	if( autoRun && !InputMap::keyForSpecialAction(eSpecialKey_AutoRun) )
	{// Force push forward when try auto run without an auto run key
		moveKeysWantDown.set(eMoveKey_F);
		moveKeysWantDown.reset(eMoveKey_B);
	}

	// Deal with strafe vs turn and interaction with mouse look mode
	const bool strafeLeftHasKey =
		InputMap::keyForSpecialAction(eSpecialKey_StrafeL) != 0;
	const bool strafeRightHasKey =
		InputMap::keyForSpecialAction(eSpecialKey_StrafeR) != 0;
	// If strafe keys not set, use turn keys instead of nothing
	if( !strafeLeftHasKey && moveKeysWantDown.test(eMoveKey_SL) )
	{
		moveKeysWantDown.reset(eMoveKey_SL);
		moveKeysWantDown.set(eMoveKey_TL);
	}
	if( !strafeRightHasKey && moveKeysWantDown.test(eMoveKey_SR) )
	{
		moveKeysWantDown.reset(eMoveKey_SR);
		moveKeysWantDown.set(eMoveKey_TR);
	}
	// If trying to turn in mouse look mode, convert to strafing if can,
	// or expect the game will do it if RMB is currently held down
	sTracker.mouseLookNeededToStrafe = false;
	if( useMouseLookMovement && moveKeysWantDown.test(eMoveKey_TL) )
	{
		if( strafeLeftHasKey )
		{// Manually convert turn key to strafe key
			moveKeysWantDown.reset(eMoveKey_TL);
			moveKeysWantDown.set(eMoveKey_SL);
		}
		else
		{
			if( !sTracker.keysHeldDown.test(VK_RBUTTON) && !lock )
			{// Don't turn or strafe until RMB held down to strafe with
				moveKeysWantDown.reset(eMoveKey_TL);
				sTracker.mouseLookNeededToStrafe = true;
			}
		}
	}
	if( useMouseLookMovement && moveKeysWantDown.test(eMoveKey_TR) )
	{
		if( strafeRightHasKey )
		{// Manually convert turn key to strafe key
			moveKeysWantDown.reset(eMoveKey_TR);
			moveKeysWantDown.set(eMoveKey_SR);
		}
		else
		{
			if( !sTracker.keysHeldDown.test(VK_RBUTTON) && !lock )
			{// Don't turn or strafe until RMB held down to strafe with
				moveKeysWantDown.reset(eMoveKey_TR);
				sTracker.mouseLookNeededToStrafe = true;
			}
		}
	}

	// Process changes to movement keys
	for(int aMoveKey = 0; aMoveKey < eMoveKey_Num; ++aMoveKey)
	{
		Command aCmd;
		aCmd.vKey = InputMap::keyForSpecialAction(
			ESpecialKey(aMoveKey + eSpecialKey_FirstMove));
		aCmd.hasKeybindSignal = true;
		aCmd.keyBindID = dropTo<u16>(
			ESpecialKey(eSpecialKey_FirstMove + aMoveKey));
		aCmd.type =
			aCmd.vKey ? eCmdType_PressAndHoldKey : eCmdType_TriggerKeyBind;
		if( sTracker.typingChatBoxString && !lock && !autoRun &&
			aCmd.vKey && !isSafeAsyncKey(aCmd.vKey) &&
			!isMouseButton(aCmd.vKey) )
		{
			// Force release this movement key while typing so can re-press it
			// once done - otherwise, if continuously held down, it might not
			// trigger movement once the chat box closes, especially if this
			// same key is pressed as part of the chat box message.
			if( sTracker.moveKeysHeld.test(aMoveKey) )
			{
				if( aCmd.vKey )
				{
					aCmd.type = eCmdType_ReleaseKey;
					sendCommand(aCmd);
				}
				sTracker.moveKeysHeld.reset(aMoveKey);
			}
		}
		else if( moveKeysWantDown.test(aMoveKey) )
		{
			if( !sTracker.moveKeysHeld.test(aMoveKey) )
			{// Press this movement key now
				sendCommand(aCmd);
				sTracker.moveKeysHeld.set(aMoveKey);
				// Re-pressing a movement key will un-sticky it
				sTracker.stickyMoveKeys.reset(aMoveKey);
			}
		}
		else
		{
			if( sTracker.moveKeysHeld.test(aMoveKey) )
			{// Release this movement key now that it is no longer wanted
				if( aCmd.vKey )
				{
					aCmd.type = eCmdType_ReleaseKey;
					sendCommand(aCmd);
				}
				sTracker.moveKeysHeld.reset(aMoveKey);
			}
			if( aCmd.vKey &&
				sTracker.stickyMoveKeys.test(aMoveKey) &&
				(!sTracker.chatBoxActive ||
				 isSafeAsyncKey(aCmd.vKey) ||
				 isMouseButton(aCmd.vKey)) )
			{// Key may be stuck down by game client - tap it again to release
				aCmd.type = eCmdType_TriggerKeyBind;
				if( !isMouseButton(aCmd.vKey) )
					sendCommand(aCmd);
				sTracker.stickyMoveKeys.reset(aMoveKey);
			}
		}
	}

	if( lock )
	{
		const bool lockY =
			sTracker.moveKeysHeld.test(eMoveKey_F) ||
			sTracker.moveKeysHeld.test(eMoveKey_B);
		const bool lockX =
			(useMouseLookMovement && sTracker.moveKeysHeld.test(eMoveKey_TL)) ||
			(useMouseLookMovement && sTracker.moveKeysHeld.test(eMoveKey_TR)) ||
			sTracker.moveKeysHeld.test(eMoveKey_SL) ||
			sTracker.moveKeysHeld.test(eMoveKey_SR);
		if( lockX && lockY )
			sTracker.autoRunMode = eAutoRunMode_StartLockXY;
		else if( lockX )
			sTracker.autoRunMode = eAutoRunMode_StartLockX;
		else if( lockY )
			sTracker.autoRunMode = eAutoRunMode_StartLockY;
	}
	else if( autoRun )
	{
		Command aCmd;
		aCmd.vKey = InputMap::keyForSpecialAction(eSpecialKey_AutoRun);
		if( aCmd.vKey )
		{
			aCmd.type = eCmdType_TriggerKeyBind;
			aCmd.keyBindID = u16(eSpecialKey_AutoRun);
			sendCommand(aCmd);
			sTracker.autoRunMode = eAutoRunMode_Started;
		}
		else
		{
			sTracker.autoRunMode = eAutoRunMode_StartLockY;
		}
	}

	switch(sTracker.autoRunMode)
	{
	case eAutoRunMode_StartLockX:
		if( sTracker.keysHeldDown.test(InputMap::keyForSpecialAction(
				ESpecialKey(eMoveKey_TL + eSpecialKey_FirstMove))) ||
			sTracker.keysHeldDown.test(InputMap::keyForSpecialAction(
				ESpecialKey(eMoveKey_TR + eSpecialKey_FirstMove))) ||
			sTracker.keysHeldDown.test(InputMap::keyForSpecialAction(
				ESpecialKey(eMoveKey_SL + eSpecialKey_FirstMove))) ||
			sTracker.keysHeldDown.test(InputMap::keyForSpecialAction(
				ESpecialKey(eMoveKey_SR + eSpecialKey_FirstMove))) )
		{
			sTracker.autoRunMode = eAutoRunMode_HoldingLockX;
		}
		break;
	case eAutoRunMode_StartLockY:
		if( sTracker.keysHeldDown.test(InputMap::keyForSpecialAction(
				ESpecialKey(eMoveKey_B + eSpecialKey_FirstMove))) ||
			sTracker.keysHeldDown.test(InputMap::keyForSpecialAction(
				ESpecialKey(eMoveKey_F + eSpecialKey_FirstMove))) )
		{
			sTracker.autoRunMode = eAutoRunMode_HoldingLockY;
		}
		break;
	case eAutoRunMode_StartLockXY:
		if( (sTracker.keysHeldDown.test(InputMap::keyForSpecialAction(
				ESpecialKey(eMoveKey_TL + eSpecialKey_FirstMove))) ||
			 sTracker.keysHeldDown.test(InputMap::keyForSpecialAction(
				ESpecialKey(eMoveKey_TR + eSpecialKey_FirstMove))) ||
			 sTracker.keysHeldDown.test(InputMap::keyForSpecialAction(
				ESpecialKey(eMoveKey_SL + eSpecialKey_FirstMove))) ||
			 sTracker.keysHeldDown.test(InputMap::keyForSpecialAction(
				ESpecialKey(eMoveKey_SR + eSpecialKey_FirstMove)))) &&
			(sTracker.keysHeldDown.test(InputMap::keyForSpecialAction(
				ESpecialKey(eMoveKey_B + eSpecialKey_FirstMove))) ||
			 sTracker.keysHeldDown.test(InputMap::keyForSpecialAction(
				ESpecialKey(eMoveKey_F + eSpecialKey_FirstMove)))) )
		{
			sTracker.autoRunMode = eAutoRunMode_HoldingLockXY;
		}
	}
}

#undef disDebugPrint
#undef INPUT_DISPATCHER_DEBUG_PRINT_SENT_INPUT
#undef INPUT_DISPATCHER_DEBUG_PRINT_SENT_MOUSE_MOTION
#undef INPUT_DISPATCHER_SIMULATION_ONLY

} // InputDispatcher
