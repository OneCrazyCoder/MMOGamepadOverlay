//------------------------------------------------------------------------------
//	Originally written by Taron Millet, except where otherwise noted
//------------------------------------------------------------------------------

#include "WindowPainter.h"

#include "HotspotMap.h"
#include "InputMap.h"
#include "Menus.h"
#include "Profile.h"
#include "WindowManager.h"

namespace WindowPainter
{

// Make the region of each overlay window obvious by drawing a frame
//#define DEBUG_DRAW_OVERLAY_FRAMES
// Make the overall overlay region obvious by drawing a frame
//#define DEBUG_DRAW_TOTAL_OVERLAY_FRAME

//------------------------------------------------------------------------------
// Const Data
//------------------------------------------------------------------------------

enum {
kMinFontPixelHeight = 6,
kMinTextPaddingX = 2,
kMinTextPaddingY = 1,
kTextPaddingDivX = 3,
kTextPaddingDivY = 6,
kNoticeStringDisplayTimePerChar = 50,
kNoticeStringMinTime = 3000,
kSystemOverlayFlashFreq = 125,
kSystemOverlayFlashTime = kSystemOverlayFlashFreq * 8,
kCacheIncreaseCountForFullReload = 64,
};

enum EAlignment
{
	eAlignment_Min,		// L or T
	eAlignment_Center,	// CX or CY
	eAlignment_Max,		// R or B
};

enum EMenuItemDrawState
{
	eMenuItemDrawState_Normal,
	eMenuItemDrawState_Selected,
	eMenuItemDrawState_Flash,
	eMenuItemDrawState_FlashSelected,

	eMenuItemDrawState_Num
};

enum EMenuItemLabelType
{
	eMenuItemLabelType_Unknown,
	eMenuItemLabelType_Empty,
	eMenuItemLabelType_String,
	eMenuItemLabelType_Bitmap,
	eMenuItemLabelType_CopyRect,
	eMenuItemLabelType_MultiIcon,
};

const char* kMenuDefaultSectionName = "Appearance";
const char* kMenuSectionPrefix = "Menu.";
const char* kBitmapsSectionName = "Bitmaps";
const char* kIconsSectionName = "LabelIcons";
const char* kAppVersionString = "Version: " __DATE__;
const char* kPositionPropName = "Position";
const char* kSyncPositionPropName = "SyncPosition";
const char* kItemTypePropName = "ItemType";
const char* kItemSizePropName = "ItemSize";
const char* kSyncItemSizePropName = "SyncItemSize";
const char* kItemDispCountPropName = "ItemDisplayCount";
const char* kAlignmentPropName = "Alignment";
const char* kSyncAlignmentPropName = "SyncAlignment";
const char* kFontNamePropName = "Font";
const char* kFontSizePropName = "FontSize";
const char* kSyncFontSizePropName = "SyncFontSize";
const char* kFontWeightPropName = "FontWeight";
const char* kGapSizePropName = "GapSize";
const char* kSyncGapSizePropName = "SyncGapSize";
const char* kTitleColorPropName = "TitleRGB";
const char* kTransColorPropName = "TransRGB";
const char* kMaxAlphaPropName = "MaxAlpha";
const char* kFadeInDelayPropName = "FadeInDelay";
const char* kFadeInTimePropName = "FadeInTime";
const char* kFadeOutDelayPropName = "FadeOutDelay";
const char* kFadeOutTimePropName = "FadeOutTime";
const char* kInactiveDelayPropName = "InactiveDelay";
const char* kInactiveAlphaPropName = "InactiveAlpha";
const char* kActiveFadeInDelayPropName = "ActiveFadeInDelay";
const char* kRadiusPropName = "Radius";
const char* kTitleHeightPropName = "TitleHeight";
const char* kSyncTitleHeightPropName = "SyncTitleHeight";
const char* kAltLabelWidthPropName = "AltLabelWidth";
const char* kSyncAltLabelWidthPropName = "SyncAltLabelWidth";
const char* kFlashTimePropName = "FlashTime";
const char* kDrawPriorityPropName = "Priority";
const char* const kBorderSizePropName[] = {
	"BorderSize",				// eMenuItemDrawState_Normal
	"SelectedBorderSize",		// eMenuItemDrawState_Selected
	"FlashBorderSize",			// eMenuItemDrawState_Flash
	"FlashSelectedBorderSize"	// eMenuItemDrawState_FlashSelected
};
const char* const kBorderColorPropName[] =
{"BorderRGB", "SelectedBorderRGB", "FlashBorderRGB", "FlashSelectedBorderRGB"};
const char* const kFontColorPropName[] =
{"LabelRGB", "SelectedLabelRGB", "FlashLabelRGB", "FlashSelectedLabelRGB"};
const char* const kItemColorPropName[] =
{"ItemRGB", "SelectedItemRGB", "FlashItemRGB", "FlashSelectedItemRGB"};
const char* const kBitmapPropName[] =
{"Bitmap", "SelectedBitmap", "FlashBitmap", "FlashSelectedBitmap"};


//------------------------------------------------------------------------------
// Local Structures
//------------------------------------------------------------------------------

struct PropString
{
	std::string str;
	bool valid;

	typedef void (PropString::*boolType)() const;
	void btFunc() const {}
	operator boolType() const { return valid ? &PropString::btFunc : 0; }
};

struct ZERO_INIT(FontInfo)
{
	HFONT handle;
	std::string name;
	double size;
	int weight;

	bool operator==(const FontInfo& rhs) const
	{ return name == rhs.name && size == rhs.size && weight == rhs.weight; }
};

struct ZERO_INIT(PenInfo)
{
	HPEN handle;
	COLORREF color;
	int width;

	bool operator==(const PenInfo& rhs) const
	{ return color == rhs.color && width == rhs.width; }
};

struct ZERO_INIT(BitmapFileInfo)
{
	HBITMAP handle;
	SIZE size;
	COLORREF maskColor;
	bool useMaskColor;
};

struct ZERO_INIT(BitmapIcon)
{
	HBITMAP image;
	HBITMAP mask;
	POINT fileTL;
	SIZE size;
	u16 fileID;

	bool operator==(const BitmapIcon& rhs) const
	{
		return
			fileID == rhs.fileID &&
			fileTL.x == rhs.fileTL.x && fileTL.y == rhs.fileTL.y &&
			size.cx == rhs.size.cx && size.cy == rhs.size.cy;
	}
};

struct ZERO_INIT(CopiedBitmapIcon)
{
	HBITMAP image;
	POINT targetTL;
	SIZE size;
	u16 hotspotID;
	u16 initialized : 1;
	u16 valid : 1;
	u16 updated : 1;
	u16 _padding : 13;
};

struct ZERO_INIT(LabelIcon)
{
	union
	{
		u16 bitmapIconID;
		u16 hotspotID;
	};
	bool copyFromTarget;
	bool valid;
};

struct ZERO_INIT(MenuPosition)
{
	Hotspot::Coord originX;
	Hotspot::Coord originY;
	u16 parentKBCycleID;
	s8 drawPriority;
	bool hotspotOrigin;

	bool operator==(const MenuPosition& rhs) const
	{ return std::memcmp(this, &rhs, sizeof(MenuPosition)) == 0; }
};

struct ZERO_INIT(MenuLayout)
{
	EMenuStyle style : 16;
	EAlignment alignmentX : 8;
	EAlignment alignmentY : 8;
	u16 sizeX;
	u16 sizeY;
	u16 titleHeight;
	u16 altLabelWidth;
	s16 gapSizeX;
	s16 gapSizeY;
	u16 maxDisplayCount;

	bool operator==(const MenuLayout& rhs) const
	{ return std::memcmp(this, &rhs, sizeof(MenuLayout)) == 0; }
};

struct ZERO_INIT(MenuAppearance)
{
	EMenuItemType itemType;
	COLORREF transColor;
	COLORREF titleColor;
	u16 flashMaxTime;
	u16 fontID;
	u8 radius;
	u8 baseRadius;

	bool operator==(const MenuAppearance& rhs) const
	{
		return
			itemType == rhs.itemType &&
			transColor == rhs.transColor &&
			titleColor == rhs.titleColor &&
			flashMaxTime == rhs.flashMaxTime &&
			fontID == rhs.fontID &&
			baseRadius == rhs.baseRadius;
	}
};

struct ZERO_INIT(MenuItemAppearance)
{
	HPEN borderPen;
	COLORREF baseColor;
	COLORREF labelColor;
	COLORREF borderColor;
	u16 bitmapIconID;
	u8 borderSize;
	u8 baseBorderSize;

	bool operator==(const MenuItemAppearance& rhs) const
	{
		return
			baseColor == rhs.baseColor &&
			labelColor == rhs.labelColor &&
			borderColor == rhs.borderColor &&
			bitmapIconID == rhs.bitmapIconID &&
			baseBorderSize == rhs.baseBorderSize;
	}
};

// Actual struct declared in WindowPainter.h
WindowAlphaInfo::WindowAlphaInfo() :
	fadeInRate(255), fadeOutRate(255),
	fadeInTime(1), fadeOutTime(1),
	fadeInDelay(0), fadeOutDelay(0),
	inactiveFadeOutDelay(0),
	activeFadeInDelay(0),
	maxAlpha(255), inactiveAlpha(255)
	{}

bool WindowAlphaInfo::operator==(const WindowAlphaInfo& rhs) const
{
	// Don't check Rates since those are derived floating-point cache values
	return
		this->fadeInTime == rhs.fadeInTime &&
		this->fadeOutTime == rhs.fadeOutTime &&
		this->fadeInDelay == rhs.fadeInDelay &&
		this->fadeOutDelay == rhs.fadeOutDelay &&
		this->inactiveFadeOutDelay == rhs.inactiveFadeOutDelay &&
		this->activeFadeInDelay == rhs.activeFadeInDelay &&
		this->maxAlpha == rhs.maxAlpha &&
		this->inactiveAlpha == rhs.inactiveAlpha;
}

struct ZERO_INIT(ResizedFontInfo)
{
	HFONT baseFontHandle, handle;
	LONG altSize;
};

struct StringScaleCacheEntry
{
	HFONT fontHandle;
	u16 width, height;
	u16 padX, padY;
};

struct MultiIconCacheEntry
{
	int dstWidth;
	u16 srcWidth;
	u16 srcHeight;
};

struct ZERO_INIT(LabelDrawCacheEntry)
{
	EMenuItemLabelType type;
	std::vector<LabelDrawCacheEntry> subLabels;
	union
	{
		StringScaleCacheEntry str;
		MultiIconCacheEntry multiIcon;
		u16 copyIconID;
		u16 bitmapIconID;
	};
};

struct MenuCacheEntry
{
	std::vector<LabelDrawCacheEntry> labelCache;
	u16 positionID;
	u16 layoutID;
	u16 appearanceID;
	u16 itemAppearanceID[eMenuItemDrawState_Num];
	u16 alphaInfoID;
	s16 maxBorderSize;

	MenuCacheEntry()
	{
		maxBorderSize = -1;
		positionID = layoutID = appearanceID = alphaInfoID = kInvalidID;
		for(int i = 0; i < eMenuItemDrawState_Num; ++i)
			itemAppearanceID[i] = kInvalidID;
	}
};

struct ZERO_INIT(CopyRectRequest)
{
	int dstL, dstT, dstW, dstH, innerDstW, innerDstH;
	RECT clipRect;
	u16 overlayID;
	u16 menuID;
	u16 rectIdx;
	u16 labelCacheIdx;
	s8 multiIconIdx;
	u8 drawCount;
	bool lowPriority;

	bool operator==(const CopyRectRequest& rhs) const
	{
		return
			dstL == rhs.dstL && dstT == rhs.dstT &&
			dstW == rhs.dstW && dstH == rhs.dstH &&
			innerDstW == rhs.innerDstW && innerDstH == rhs.innerDstH &&
			EqualRect(&clipRect, &rhs.clipRect) &&
			overlayID == rhs.overlayID &&
			menuID == rhs.menuID &&
			rectIdx == rhs.rectIdx &&
			labelCacheIdx == rhs.labelCacheIdx &&
			multiIconIdx == rhs.multiIconIdx;
	}
};

struct OverlayPaintState
{
	std::vector<RECT> rects;
	std::vector<u8> rectDrawCount;
	std::vector<CopyRectRequest> copyRectQueue;
	int flashStartTime;
	u16 selection;
	u16 flashing;
	u16 prevFlashing;
	bool disabled; // don't draw selected item differently

	OverlayPaintState() :
		flashStartTime(),
		selection(kInvalidID),
		flashing(kInvalidID),
		prevFlashing(kInvalidID),
		disabled(false)
	{}
};

struct ZERO_INIT(DrawData)
{
	HDC hdc;
	SIZE targetSize;
	int overlayID;
	int menuID;
	EMenuItemDrawState itemDrawState;
	bool firstDraw;
	bool useCopyIcons;
};


//------------------------------------------------------------------------------
// Static Variables
//------------------------------------------------------------------------------

static std::vector<FontInfo> sFonts;
static std::vector<PenInfo> sPens;
static std::vector<BitmapFileInfo> sBitmapFiles;
static std::vector<BitmapIcon> sBitmapIcons;
static StringToValueMap<LabelIcon> sLabelIcons;
static std::vector<MenuPosition> sMenuPositions;
static std::vector<MenuLayout> sMenuLayouts;
static std::vector<MenuAppearance> sMenuAppearances;
static std::vector<MenuItemAppearance> sMenuItemAppearances;
static std::vector<WindowAlphaInfo> sMenuAlphaInfo;
static std::vector<OverlayPaintState> sOverlayPaintStates;
static std::vector<MenuCacheEntry> sMenuDrawCache;
static std::vector<ResizedFontInfo> sAutoSizedFonts;
static std::vector<CopiedBitmapIcon> sCopiedIcons;
static std::vector<CopyRectRequest> sAutoRefreshCopyRectQueue;
static std::wstring sErrorMessage;
static std::wstring sNoticeMessage;
static HDC sBitmapDrawSrc = NULL;
static HRGN sClipRegion = NULL;
static SystemPaintFunc sSystemOverlayPaintFunc = NULL;
static int sBitmapsProfileSectionID = 0;
static int sErrorMessageTimer = 0;
static int sNoticeMessageTimer = 0;
static int sSystemBorderFlashTimer = 0;
static int sCopyIconUpdateRate = 100;
static int sCopyIconsPerFrame = 2;
static int sTargetCopiesAllowedThisFrame = 0;
static int sCopyIconPriorityLevel = 0;
static int sAutoRefreshCopyRectTime = 0;
static int sCacheIncreaseCount = 0;
static std::string sParseSectName;
static std::string sParsePropName;
static bool sNewProfileDataFetched = false;
static bool sCopiedIconResetNeeded = false;


//------------------------------------------------------------------------------
// Local Functions
//------------------------------------------------------------------------------

static COLORREF stringToRGB(
	const std::string& theString, const size_t theStartPos = 0)
{
	DBG_ASSERT(theStartPos <= theString.size());
	size_t aPos = theStartPos;
	std::string aCompStr = fetchNextItem(theString, aPos);
	u32 aCompInt = stringToInt(aCompStr);
	bool encounteredError =
		aCompStr.empty() ||
		aPos >= theString.size() ||
		theString[aPos] != ',' ||
		!isAnInteger(aCompStr) ||
		aCompInt < 0 || aCompInt > 255;
	const u32 r = encounteredError ? 0 : u8(aCompInt);
	aCompStr = fetchNextItem(theString, ++aPos);
	aCompInt = stringToInt(aCompStr);
	encounteredError = encounteredError ||
		aCompStr.empty() ||
		aPos >= theString.size() ||
		theString[aPos] != ',' ||
		!isAnInteger(aCompStr) ||
		aCompInt < 0 || aCompInt > 255;
	const u32 g = encounteredError ? 0 : u8(aCompInt);
	aCompStr = fetchNextItem(theString, ++aPos);
	aCompInt = stringToInt(aCompStr);
	encounteredError = encounteredError ||
		aCompStr.empty() ||
		!isAnInteger(aCompStr) ||
		aCompInt < 0 || aCompInt > 255;
	const u32 b = encounteredError ? 0 : u8(aCompInt);
	if( encounteredError )
	{
		logError("Failed to parse RGB value '%s' for '[%s]/%s='",
			&theString.c_str()[theStartPos],
			sParseSectName.c_str(),
			sParsePropName.c_str());
	}

	return RGB(r, g, b);
}


static LONG stringToWidth(const std::string& theString, size_t& thePos)
{
	// Calling code will have to do error checking (thePos != theString.size())
	// since this may be part of a larger string like "width, height"
	const double aSum = stringToDoubleSum(theString, thePos);
	return LONG(clamp(floor(aSum + 0.5), double(LONG_MIN), double(LONG_MAX)));
}


static SIZE stringToSize(const std::string& theString, size_t thePos = 0)
{
	SIZE result;
	result.cx = stringToWidth(theString, thePos);
	if( thePos >= theString.size() )
	{// Only width was specified - use same value for both
		result.cy = result.cx;
		return result;
	}
	if( theString[thePos] != ',' &&
		theString[thePos] != 'x' &&
		theString[thePos] != 'X' )
	{// Appropriate character separating width from height not found!
		result.cx = 0x10000; // calling code should check for this for invalid
		return result;
	}
	result.cy = stringToWidth(theString, ++thePos);
	if( thePos != theString.size() )
	{// Garbage found after end of otherwise proper size string!
		result.cx = result.cy = 0x10000; // invalid size
	}
	return result;
}


static void createBaseFontHandle(FontInfo& theFontInfo)
{
	DBG_ASSERT(theFontInfo.handle == NULL);
	const int aFontPointSize = int(gUIScale * theFontInfo.size);
	HDC hdc = GetDC(NULL);
	const int aFontHeight =
		-MulDiv(aFontPointSize, GetDeviceCaps(hdc, LOGPIXELSY), 72);
	ReleaseDC(NULL, hdc);
	// Below always succeeds with fallbacks even if the font name was
	// typed in wrong, so don't need to report error back to user here
	// (they'll just have to notice the font looks off and check the name)
	theFontInfo.handle = CreateFont(
		aFontHeight, // Height of the font
		0, // Width of the font
		0, // Angle of escapement
		0, // Orientation angle
		theFontInfo.weight, // Font weight
		FALSE, // Italic
		FALSE, // Underline
		FALSE, // Strikeout
		DEFAULT_CHARSET, // Character set identifier
		OUT_DEFAULT_PRECIS, // Output precision
		CLIP_DEFAULT_PRECIS, // Clipping precision
		DEFAULT_QUALITY, // Output quality
		DEFAULT_PITCH | FF_DONTCARE, // Pitch and family
		widen(theFontInfo.name).c_str() // Font face name
	);
}


static HPEN getBorderPenHandle(int theBorderWidth, COLORREF theBorderColor)
{
	PenInfo aPenInfo;
	if( theBorderWidth <= 0 )
	{
		aPenInfo.width = 0;
		aPenInfo.color = RGB(0, 0, 0);
	}
	else
	{
		aPenInfo.width = theBorderWidth;
		aPenInfo.color = theBorderColor;
	}
	for(int i = 0, end = intSize(sPens.size()); i < end; ++i)
	{
		if( sPens[i] == aPenInfo )
			return sPens[i].handle;
	}
	++sCacheIncreaseCount;
	aPenInfo.handle = CreatePen(
		aPenInfo.width ? PS_INSIDEFRAME : PS_NULL,
		aPenInfo.width,
		aPenInfo.color);
	sPens.push_back(aPenInfo);
	return sPens.back().handle;
}


static BitmapFileInfo loadBitmapFile(
	Profile::PropertyMapPtr theBitmapsPropMap,
	int theBitmapPropID)
{
	DBG_ASSERT(size_t(theBitmapPropID) < sBitmapFiles.size());
	BitmapFileInfo& theSrcFileInfo = sBitmapFiles[theBitmapPropID];
	if( theSrcFileInfo.handle )
		return theSrcFileInfo;

	const std::string& theBitmapDesc =
		theBitmapsPropMap->vals()[theBitmapPropID].str;
	size_t aStrPos = 0;
	const std::string& aFilePath = fetchNextItem(theBitmapDesc, aStrPos);
	if( aFilePath.empty() )
		return theSrcFileInfo;

	// Convert given path into a wstring absolute path w/ .bmp extension
	const std::wstring aFilePathW =
		widen(removeExtension(toAbsolutePath(aFilePath)) + ".bmp");

	if( !isValidFilePath(aFilePathW) )
	{
		logError("Could not find requested bitmap file %s!",
			aFilePath.c_str());
		return theSrcFileInfo;
	}

	theSrcFileInfo.handle = (HBITMAP)LoadImage(
		NULL, aFilePathW.c_str(), IMAGE_BITMAP, 0, 0, LR_LOADFROMFILE);
	if( !theSrcFileInfo.handle )
	{
		logError("Could not load bitmap %s. Wrong file format?",
			aFilePath.c_str());
		return theSrcFileInfo;
	}

	++sCacheIncreaseCount;
	sNewProfileDataFetched = true;
	BITMAP aBitmapStruct;
	GetObject(theSrcFileInfo.handle, sizeof(aBitmapStruct), &aBitmapStruct);
	theSrcFileInfo.size.cx = aBitmapStruct.bmWidth;
	theSrcFileInfo.size.cy = aBitmapStruct.bmHeight;

	if( aStrPos < theBitmapDesc.size() )
	{
		theSrcFileInfo.useMaskColor = true;
		theSrcFileInfo.maskColor = stringToRGB(theBitmapDesc, ++aStrPos);
	}

	return theSrcFileInfo;
}


static void createBitmapIconImage(int theIconID)
{
	DBG_ASSERT(size_t(theIconID) < sBitmapIcons.size());
	BitmapIcon& theIcon = sBitmapIcons[theIconID];
	DBG_ASSERT(theIcon.image == NULL);
	DBG_ASSERT(theIcon.mask == NULL);
	DBG_ASSERT(theIcon.fileID < sBitmapFiles.size());
	const BitmapFileInfo& theSrcBitmapFileInfo = sBitmapFiles[theIcon.fileID];

	HDC hdcSrc = CreateCompatibleDC(NULL);
	HBITMAP hOldSrcBitmap = (HBITMAP)
		SelectObject(hdcSrc, theSrcBitmapFileInfo.handle);
	HDC hdcImage = CreateCompatibleDC(NULL);
	theIcon.image = CreateCompatibleBitmap(
		hdcSrc, theIcon.size.cx, theIcon.size.cy);
	HBITMAP hOldImageBitmap = (HBITMAP)
		SelectObject(hdcImage, theIcon.image);

	// Copy source to image bitmap
	BitBlt(
		hdcImage, 0, 0, theIcon.size.cx, theIcon.size.cy,
		hdcSrc, theIcon.fileTL.x, theIcon.fileTL.y, SRCCOPY);

	if( sBitmapFiles[theIcon.fileID].useMaskColor )
	{
		HDC hdcMask = CreateCompatibleDC(NULL);
		theIcon.mask = CreateBitmap(
			theIcon.size.cx, theIcon.size.cy, 1, 1, NULL);
		HBITMAP hOldMaskBitmap = (HBITMAP)
			SelectObject(hdcMask, theIcon.mask);

		// Generate 1-bit - maskColor areas become 1, opaque areas become 0
		SetBkColor(hdcImage, sBitmapFiles[theIcon.fileID].maskColor);
		BitBlt(
			hdcMask, 0, 0, theIcon.size.cx, theIcon.size.cy,
			hdcImage, 0, 0, SRCCOPY);

		// Change maskColor pixels in the image bitmap to black
		BitBlt(
			hdcImage, 0, 0, theIcon.size.cx, theIcon.size.cy,
			hdcMask, 0, 0, SRCINVERT);

		SelectObject(hdcMask, hOldMaskBitmap);
		DeleteDC(hdcMask);
	}

	SelectObject(hdcImage, hOldImageBitmap);
	DeleteDC(hdcImage);
	SelectObject(hdcSrc, hOldSrcBitmap);
	DeleteDC(hdcSrc);
}


static int getOrCreateBitmapIconID(const std::string& theIconDesc)
{
	int anID = 0;
	size_t aStrPos = 0;
	const std::string& theBitmapKey = fetchNextItem(theIconDesc, aStrPos, ":");
	Profile::PropertyMapPtr aBitmapFilesSection =
		Profile::getSectionProperties(sBitmapsProfileSectionID);
	const int aBitmapFileID = aBitmapFilesSection->findIndex(theBitmapKey);

	// Bitmap name not found, but might be a hotspot, so don't give error here!
	if( aBitmapFileID >= aBitmapFilesSection->size() )
		return anID;

	// Get/load source bitmap file
	sParseSectName = kBitmapsSectionName;
	sParsePropName = aBitmapFilesSection->keys()[aBitmapFileID];
	const BitmapFileInfo& theSrcBitmapFileInfo =
		loadBitmapFile(aBitmapFilesSection, aBitmapFileID);
	if( !theSrcBitmapFileInfo.handle )
		return anID;

	BitmapIcon anIcon;
	anIcon.fileID = dropTo<u16>(aBitmapFileID);
	if( aStrPos >= theIconDesc.size() - 1 )
	{// Use entire bitmap
		anIcon.fileTL.x = 0;
		anIcon.fileTL.y = 0;
		anIcon.size = theSrcBitmapFileInfo.size;
	}
	else
	{// Use region of bitmap
		anIcon.fileTL.x = dropTo<LONG>(stringToInt(
			fetchNextItem(theIconDesc, ++aStrPos)));
		anIcon.fileTL.y = dropTo<LONG>(stringToInt(
			fetchNextItem(theIconDesc, ++aStrPos)));
		anIcon.size.cx = dropTo<LONG>(stringToInt(
			fetchNextItem(theIconDesc, ++aStrPos)));
		anIcon.size.cy = dropTo<LONG>(stringToInt(
			fetchNextItem(theIconDesc, ++aStrPos)));
		if( anIcon.size.cx <= 0 || anIcon.size.cy <= 0 ||
			anIcon.fileTL.x < 0 || anIcon.fileTL.y < 0 ||
			anIcon.fileTL.x + anIcon.size.cx >= theSrcBitmapFileInfo.size.cx ||
			anIcon.fileTL.y + anIcon.size.cy >= theSrcBitmapFileInfo.size.cy)
		{
			logError("Invalid dimensions (%d, %d, %d, %d) for bitmap '%s'!",
				anIcon.fileTL.x, anIcon.fileTL.y,
				anIcon.size.cx, anIcon.size.cy,
				theBitmapKey.c_str());
			return anID;
		}
	}

	// Check to see if already have created an icon with these parameters
	for(int end = intSize(sBitmapIcons.size()); anID < end; ++anID)
	{
		if( sBitmapIcons[anID] == anIcon )
			return anID;
	}

	++sCacheIncreaseCount;
	sBitmapIcons.push_back(anIcon);
	createBitmapIconImage(anID);
	return anID;
}


static int getOrCreateFontID(const FontInfo& theFontInfo)
{
	int anID = 0;
	for(int end = intSize(sFonts.size()); anID < end; ++anID)
	{
		if( sFonts[anID] == theFontInfo )
			return anID;
	}
	++sCacheIncreaseCount;
	sFonts.push_back(theFontInfo);
	createBaseFontHandle(sFonts.back());
	return anID;
}


static int getOrCreateMenuPositionID(
	const MenuPosition& theMenuPosInfo)
{
	int anID = 0;
	for(int end = intSize(sMenuPositions.size()); anID < end; ++anID)
	{
		if( sMenuPositions[anID] == theMenuPosInfo )
			return anID;
	}
	++sCacheIncreaseCount;
	sMenuPositions.push_back(theMenuPosInfo);
	return anID;
}


static int getOrCreateMenuLayoutID(
	const MenuLayout& theLayoutInfo)
{
	int anID = 0;
	for(int end = intSize(sMenuLayouts.size()); anID < end; ++anID)
	{
		if( sMenuLayouts[anID] == theLayoutInfo )
			return anID;
	}
	++sCacheIncreaseCount;
	sMenuLayouts.push_back(theLayoutInfo);
	return anID;
}


static int getOrCreateBaseAppearanceID(
	const MenuAppearance& theMenuAppInfo)
{
	int anID = 0;
	for(int end = intSize(sMenuAppearances.size()); anID < end; ++anID)
	{
		if( sMenuAppearances[anID] == theMenuAppInfo )
			return anID;
	}
	++sCacheIncreaseCount;
	sMenuAppearances.push_back(theMenuAppInfo);
	return anID;
}


static int getOrCreateItemAppearanceID(
	const MenuItemAppearance& theItemAppInfo)
{
	int anID = 0;
	for(int end = intSize(sMenuItemAppearances.size()); anID < end; ++anID)
	{
		if( sMenuItemAppearances[anID] == theItemAppInfo )
			return anID;
	}
	++sCacheIncreaseCount;
	sMenuItemAppearances.push_back(theItemAppInfo);
	return anID;
}


static int getOrCreateAlphaInfoID(
	const WindowAlphaInfo& theAlphaInfo)
{
	int anID = 0;
	for(int end = intSize(sMenuAlphaInfo.size()); anID < end; ++anID)
	{
		if( sMenuAlphaInfo[anID] == theAlphaInfo )
			return anID;
	}
	++sCacheIncreaseCount;
	sMenuAlphaInfo.push_back(theAlphaInfo);
	return anID;
}


static void setLabelIcon(
	const std::string& theTextLabel,
	const std::string& theIconDesc,
	bool ignoreRangeSuffix = false)
{
	if( !ignoreRangeSuffix )
	{// Possibly a range of labels specified as "Name1-12 = Something#"
		int aRangeStartIdx, aRangeEndIdx;
		std::string aLabelBaseName;
		if( fetchRangeSuffix(
				theTextLabel, aLabelBaseName,
				aRangeStartIdx, aRangeEndIdx) )
		{
			for(int i = aRangeStartIdx; i <= aRangeEndIdx; ++i)
			{
				const std::string& aNumberedDesc =
					replaceAllCharWithInt(theIconDesc, '#', i);
				setLabelIcon(aLabelBaseName + toString(i), aNumberedDesc, true);
			}
			return;
		}
	}

	LabelIcon aNewIcon;
	if( isEffectivelyEmptyString(theIconDesc) )
	{
		sLabelIcons.setValue(theTextLabel, aNewIcon);
		return;
	}

	// Check if is a bitmap icon description
	aNewIcon.bitmapIconID =
		dropTo<u16>(getOrCreateBitmapIconID(theIconDesc));
	if( !aNewIcon.bitmapIconID )
	{// Nope! Copy-from-screen hotspot instead?
		aNewIcon.hotspotID =
			dropTo<u16>(HotspotMap::hotspotIDFromName(theIconDesc));
		if( !aNewIcon.hotspotID )
		{
			logError("Could not identify '%s' as either a Bitmap or Hotspot "
				"description for label icon \"%s\"!", 
				theIconDesc.c_str(),
				theTextLabel.c_str());
			sLabelIcons.setValue(theTextLabel, aNewIcon);
			return;
		}
		const Hotspot& aNewHotspot = HotspotMap::getHotspot(aNewIcon.hotspotID);
		if( (aNewHotspot.w == 0 || aNewHotspot.h == 0) &&
			HotspotMap::isValidHotspotID(aNewIcon.hotspotID) )
		{
			logError("Copy-from-screen label '%s' set to hotspot '%s' "
				"which has 0 for width or height, so nothing to copy!",
				theTextLabel.c_str(),
				HotspotMap::hotspotLabel(aNewIcon.hotspotID));
			sLabelIcons.setValue(theTextLabel, aNewIcon);
			return;
		}
		aNewIcon.copyFromTarget = true;
	}

	aNewIcon.valid = true;
	sLabelIcons.setValue(theTextLabel, aNewIcon);
}


static inline PropString getPropString(
	Profile::PropertyMapPtr thePropMap,
	const std::string& thePropName)
{
	PropString result;
	result.str = Profile::getStr(thePropMap, thePropName);
	result.valid = !isEffectivelyEmptyString(result.str);
	sParsePropName = thePropName;
	return result;
}


static PropString getSyncingPropString(
	Profile::PropertyMapPtr thePropMap,
	const std::string& theNormalPropName,
	const std::string& theSyncPropName)
{
	PropString result;
	result.str = Profile::getStr(thePropMap, theSyncPropName);
	result.valid = !isEffectivelyEmptyString(result.str);
	sParsePropName = theSyncPropName;
	if( !result.valid )
	{
		result.str = Profile::getStr(thePropMap, theNormalPropName);
		result.valid = !isEffectivelyEmptyString(result.str);
		sParsePropName = theNormalPropName;
	}
	return result;
}



static void fetchMenuPositionProperties(
	Profile::PropertyMapPtr thePropMap,
	MenuPosition& theDestPosition)
{
	sNewProfileDataFetched = true;
	if( PropString p = getSyncingPropString(
			thePropMap, kPositionPropName, kSyncPositionPropName) )
	{
		// Might be the name of a hotspot, or just in the format of one
		if( HotspotMap::hotspotIDFromName(p.str) )
		{
			// Will get position from a hotspot via InputMap instead
			theDestPosition.hotspotOrigin = true;
		}
		else
		{
			theDestPosition.hotspotOrigin = false;
			size_t aPos = 0;
			theDestPosition.originX = stringToCoord(p.str, aPos);
			bool valid = aPos < p.str.size() &&
				(p.str[aPos] == ',' ||
				 p.str[aPos] == 'x' ||
				 p.str[aPos] == 'X');
			if( valid )
			{
				theDestPosition.originY = stringToCoord(p.str, ++aPos);
				valid = aPos == p.str.size();
			}
			if( !valid )
			{
				logError("Error parsing Position '%s' for '[%s]!",
					p.str.c_str(), sParseSectName.c_str());
			}
		}
	}

	if( PropString p = getPropString(thePropMap, kDrawPriorityPropName) )
	{
		theDestPosition.drawPriority =
			s8(clamp(stringToInt(p.str), -100, 100));
	}
}


static void fetchMenuLayoutProperties(
	Profile::PropertyMapPtr thePropMap,
	MenuLayout& theDestLayout)
{
	sNewProfileDataFetched = true;
	if( PropString p = getSyncingPropString(
			thePropMap, kAlignmentPropName, kSyncAlignmentPropName) )
	{
		size_t aPos = 0;
		Hotspot::Coord aCoord = stringToCoord(p.str, aPos);
		bool valid = aPos < p.str.size() && aCoord.offset == 0 &&
			(p.str[aPos] == ',' || p.str[aPos] == 'x' || p.str[aPos] == 'X');
		if( valid )
		{
			theDestLayout.alignmentX =
				aCoord.anchor < 0x4000	? eAlignment_Min :
				aCoord.anchor > 0xC000	? eAlignment_Max :
				/*otherwise*/			  eAlignment_Center;
			aCoord = stringToCoord(p.str, ++aPos);
			valid = aPos == p.str.size() && aCoord.offset == 0;
			if( valid )
			{
				theDestLayout.alignmentY =
					aCoord.anchor < 0x4000	? eAlignment_Min :
					aCoord.anchor > 0xC000	? eAlignment_Max :
					/*otherwise*/			  eAlignment_Center;
			}
		}
		if( !valid )
		{
			logError("Error parsing Alignment '%s' for [%s]!",
				p.str.c_str(), sParseSectName.c_str());
		}	
	}

	if( PropString p = getSyncingPropString(
			thePropMap, kItemSizePropName, kSyncItemSizePropName) )
	{
		const SIZE& aSize = stringToSize(p.str);
		if( aSize.cx <= 0 || aSize.cx > 0xFFFF ||
			aSize.cy <= 0 || aSize.cy > 0xFFFF )
		{
			logError("Invalid size values (%d x %d) for '[%s]/%s='!",
				aSize.cx, aSize.cy,
				sParseSectName.c_str(), sParsePropName.c_str());
		}
		else
		{
			theDestLayout.sizeX = dropTo<u16>(aSize.cx);
			theDestLayout.sizeY = dropTo<u16>(aSize.cy);
		}
	}

	if( PropString p = getSyncingPropString(
			thePropMap, kGapSizePropName, kSyncGapSizePropName) )
	{
		const SIZE& aSize = stringToSize(p.str);
		if( aSize.cx < -0x8000 || aSize.cx > 0x7FFF ||
			aSize.cy < -0x8000 || aSize.cy > 0x7FFF )
		{
			logError("Invalid size values (%d x %d) for '[%s]/%s='!",
				aSize.cx, aSize.cy,
				sParseSectName.c_str(), sParsePropName.c_str());
		}
		else
		{
			theDestLayout.gapSizeX = dropTo<s16>(aSize.cx);
			theDestLayout.gapSizeY = dropTo<s16>(aSize.cy);
		}
	}

	if( PropString p = getSyncingPropString(
			thePropMap, kTitleHeightPropName, kSyncTitleHeightPropName) )
	{
		size_t aPos = 0;
		const LONG aHeight = stringToWidth(p.str, aPos);
		if( aHeight < 0 || aHeight > 0xFFFF || aPos != p.str.size() )
		{
			logError("Invalid height value '%s' for '[%s]/%s='!",
				p.str.c_str(), sParseSectName.c_str(), sParsePropName.c_str());
		}
		else
		{
			theDestLayout.titleHeight = dropTo<u16>(aHeight);
		}
	}

	if( PropString p = getSyncingPropString(
			thePropMap, kAltLabelWidthPropName, kSyncAltLabelWidthPropName) )
	{
		size_t aPos = 0;
		const LONG aWidth = stringToWidth(p.str, aPos);
		if( aWidth < 0 || aWidth > 0xFFFF || aPos != p.str.size() )
		{
			logError("Invalid width value '%s' for '[%s]/%s='!",
				p.str.c_str(), sParseSectName.c_str(), sParsePropName.c_str());
		}
		else
		{
			theDestLayout.altLabelWidth = dropTo<u16>(aWidth);
		}
	}

	if( PropString p = getPropString(thePropMap, kItemDispCountPropName) )
	{
		theDestLayout.maxDisplayCount =
			u16(clamp(stringToInt(p.str), 0, 0xFFFF));
	}
}


static void fetchBaseAppearanceProperties(
	Profile::PropertyMapPtr thePropMap,
	MenuAppearance& theDestAppearance)
{
	sNewProfileDataFetched = true;
	if( PropString p = getPropString(thePropMap, kItemTypePropName) )
	{
		const EMenuItemType anItemType = menuItemTypeNameToID(p.str);
		if( anItemType >= eMenuItemType_Num )
		{
			logError("Unrecognized Menu Item Type '%s' for '[%s]!",
				p.str.c_str(), sParseSectName.c_str());
		}
		else
		{
			theDestAppearance.itemType = anItemType;
		}
	}

	if( PropString p = getPropString(thePropMap, kTransColorPropName) )
		theDestAppearance.transColor = stringToRGB(p.str);
	if( PropString p = getPropString(thePropMap, kTitleColorPropName) )
		theDestAppearance.titleColor = stringToRGB(p.str);
	if( PropString p = getPropString(thePropMap, kFlashTimePropName) )
	{
		theDestAppearance.flashMaxTime = u16(clamp(
			stringToInt(p.str), 0, 0xFFFF));
	}
	if( PropString p = getPropString(thePropMap, kRadiusPropName) )
	{
		size_t aPos = 0;
		const LONG aRadius = stringToWidth(p.str, aPos);
		if( aRadius < 0 || aRadius > 0xFF || aPos != p.str.size() )
		{
			logError("Invalid radius value '%s' for '[%s]/%s='! - "
				"must be 0 to 255!",
				p.str.c_str(),
				sParseSectName.c_str(),
				sParsePropName.c_str());
		}
		else
		{
			theDestAppearance.baseRadius = dropTo<u8>(aRadius);
			theDestAppearance.radius =
				u8(clamp(int(aRadius * gUIScale + 0.5), 0, 0xFF));
		}
	}
	
	PropString aFontNameProp = getPropString(thePropMap, kFontNamePropName);
	PropString aFontWeightProp = getPropString(thePropMap, kFontWeightPropName);
	PropString aFontSizeProp = getSyncingPropString(
		thePropMap, kFontSizePropName, kSyncFontSizePropName);
	if( aFontNameProp || aFontSizeProp || aFontWeightProp )
	{
		FontInfo aNewFont = sFonts[theDestAppearance.fontID];
		aNewFont.handle = NULL;
		if( aFontNameProp ) aNewFont.name = aFontNameProp.str;
		if( aFontWeightProp )
			aNewFont.weight = stringToInt(aFontWeightProp.str);
		if( aFontSizeProp )
		{
			size_t aPos = 0;
			aNewFont.size = stringToDoubleSum(aFontSizeProp.str, aPos);
			if( aPos != aFontSizeProp.str.size() )
			{
				logError(
					"Invalid Font Size '%s' for [%s]!",
					aFontSizeProp.str.c_str(),
					sParseSectName.c_str());
				aNewFont.size = 4.4 / gUIScale;
			}
			else if( int(aNewFont.size * gUIScale) < 4 )
			{
				logError(
					"Font Size for [%s] too small for current UI Scale "
					"(%d scales to %d yet must be 4 or more)!",
					sParseSectName.c_str(),
					int(aNewFont.size),
					int(aNewFont.size * gUIScale));
				aNewFont.size = 4.4 / gUIScale;
			}
		}
		theDestAppearance.fontID = dropTo<u16>(getOrCreateFontID(aNewFont));
	}
}


static PropString getPropStringForDrawState(
	Profile::PropertyMapPtr thePropMap,
	const char* const * thePropNameArray,
	EMenuItemDrawState theDrawState)
{
	PropString result = getPropString(thePropMap,
		thePropNameArray[theDrawState]);
	if( !result.valid )
	{
		switch(theDrawState)
		{
		case eMenuItemDrawState_FlashSelected:
			// Try getting "flash" appearance version of this property
			result = getPropString(thePropMap,
				thePropNameArray[eMenuItemDrawState_Flash]);
			if( result.valid )
				break;
			// If that didn't exist, try getting "selected" version
			result = getPropString(thePropMap,
				thePropNameArray[eMenuItemDrawState_Selected]);
			if( result.valid )
				break;
			// Fall through
		case eMenuItemDrawState_Selected:
		case eMenuItemDrawState_Flash:
			// Try getting normal appearance version of this property
			result = getPropString(thePropMap,
				thePropNameArray[eMenuItemDrawState_Normal]);
			break;
		}
	}

	return result;
}


static void fetchItemAppearanceProperties(
	Profile::PropertyMapPtr thePropMap,
	MenuItemAppearance& theDestAppearance,
	EMenuItemDrawState theDrawState)
{
	sNewProfileDataFetched = true;
	if( PropString p = getPropStringForDrawState(
			thePropMap, kItemColorPropName, theDrawState) )
	{
		theDestAppearance.baseColor = stringToRGB(p.str);
	}
	if( PropString p = getPropStringForDrawState(
			thePropMap, kFontColorPropName, theDrawState) )
	{
		theDestAppearance.labelColor = stringToRGB(p.str);
	}
	if( PropString p = getPropStringForDrawState(
			thePropMap, kBorderColorPropName, theDrawState) )
	{
		theDestAppearance.borderColor = stringToRGB(p.str);
		theDestAppearance.borderPen = NULL;
	}
	if( PropString p = getPropStringForDrawState(
			thePropMap, kBorderSizePropName, theDrawState) )
	{
		size_t aPos = 0;
		const LONG aSize = stringToWidth(p.str, aPos);
		if( aSize < 0 || aSize > 0xFF || aPos != p.str.size() )
		{
			logError("Invalid size value '%s' for '[%s]/%s='! - "
				"must be 0 to 255!",
				p.str.c_str(),
				sParseSectName.c_str(),
				sParsePropName.c_str());
		}
		else
		{
			theDestAppearance.baseBorderSize = dropTo<u8>(aSize);
		}
		theDestAppearance.borderSize = 0;
		theDestAppearance.borderPen = NULL;
		if( theDestAppearance.baseBorderSize > 0 )
		{
			theDestAppearance.borderSize = u8(clamp(int(
				theDestAppearance.baseBorderSize * gUIScale), 1, 0xFF));
		}
	}
	if( PropString p = getPropStringForDrawState(
			thePropMap, kBitmapPropName, theDrawState) )
	{
		theDestAppearance.bitmapIconID =
			dropTo<u16>(getOrCreateBitmapIconID(p.str));
		if( !theDestAppearance.bitmapIconID )
		{
			logError("Failed to parse Bitmap region '%s' for [%s]/%s='!",
				p.str.c_str(), sParseSectName.c_str(), sParsePropName.c_str());
		}
	}

	if( !theDestAppearance.borderPen )
	{
		theDestAppearance.borderPen = getBorderPenHandle(
			theDestAppearance.borderSize,
			theDestAppearance.borderColor);
	}
}


static void fetchAlphaFadeProperties(
	Profile::PropertyMapPtr thePropMap,
	WindowAlphaInfo& theDestAlpha)
{
	const WindowAlphaInfo anOldAlphaInfo = theDestAlpha;
	if( PropString p = getPropString(thePropMap, kMaxAlphaPropName) )
		theDestAlpha.maxAlpha = u8(clamp(stringToInt(p.str), 0, 0xFF));
	if( PropString p = getPropString(thePropMap, kInactiveAlphaPropName) )
		theDestAlpha.inactiveAlpha = u8(clamp(stringToInt(p.str), 0, 0xFF));
	if( PropString p = getPropString(thePropMap, kFadeInTimePropName) )
		theDestAlpha.fadeInTime = u16(clamp(stringToInt(p.str), 1, 0xFFFF));
	if( PropString p = getPropString(thePropMap, kFadeOutTimePropName) )
		theDestAlpha.fadeOutTime = u16(clamp(stringToInt(p.str), 1, 0xFFFF));
	if( PropString p = getPropString(thePropMap, kFadeInDelayPropName) )
		theDestAlpha.fadeInDelay = u16(clamp(stringToInt(p.str), 0, 0xFFFF));
	if( PropString p = getPropString(thePropMap, kFadeOutDelayPropName) )
		theDestAlpha.fadeOutDelay =
			u16(clamp(stringToInt(p.str), 0, 0xFFFF));
	if( PropString p = getPropString(thePropMap, kInactiveDelayPropName) )
		theDestAlpha.inactiveFadeOutDelay =
			u16(clamp(stringToInt(p.str), 0, 0xFFFF));
	if( PropString p = getPropString(thePropMap, kActiveFadeInDelayPropName) )
		theDestAlpha.activeFadeInDelay =
			u16(clamp(stringToInt(p.str), 0, 0xFFFF));

	if( !(anOldAlphaInfo == theDestAlpha) )
	{// Cache fade rate to avoid doing this calculation every frame
		theDestAlpha.fadeInRate =
			double(theDestAlpha.maxAlpha) / double(theDestAlpha.fadeInTime);
		theDestAlpha.fadeOutRate =
			double(theDestAlpha.maxAlpha) / double(theDestAlpha.fadeOutTime);
	}
}


static MenuPosition getMenuPosition(int theMenuID)
{
	// Check if already have index of valid cached info
	MenuCacheEntry& theMenuCacheEntry = sMenuDrawCache[theMenuID];
	if( theMenuCacheEntry.positionID >= sMenuPositions.size() )
	{
		// Collect default data from root menu and/or default settings
		const int theRootMenuID = InputMap::rootMenuOfMenu(theMenuID);
		MenuPosition aMenuPosition =
			(theRootMenuID != theMenuID)
				? getMenuPosition(theRootMenuID)
				: sMenuPositions[0];
		// Add overrides from this menu's profile data
		aMenuPosition.parentKBCycleID =
			dropTo<u16>(InputMap::menuKeyBindCycleID(theMenuID));
		sParseSectName = Profile::allSections().keys()
			[InputMap::menuSectionID(theMenuID)];
		fetchMenuPositionProperties(
			Profile::getSectionProperties(InputMap::menuSectionID(theMenuID)),
			aMenuPosition);
		// Add the data to the cache
		theMenuCacheEntry.positionID = dropTo<u16>(
			getOrCreateMenuPositionID(aMenuPosition));
		DBG_ASSERT(theMenuCacheEntry.positionID < sMenuPositions.size());
	}

	return sMenuPositions[theMenuCacheEntry.positionID];
}


static MenuLayout getMenuLayout(int theMenuID)
{
	MenuCacheEntry& theMenuCacheEntry = sMenuDrawCache[theMenuID];
	if( theMenuCacheEntry.layoutID >= sMenuLayouts.size() )
	{
		const int theRootMenuID = InputMap::rootMenuOfMenu(theMenuID);
		MenuLayout aMenuLayout =
			(theRootMenuID != theMenuID)
				? getMenuLayout(theRootMenuID)
				: sMenuLayouts[0];
		aMenuLayout.style = InputMap::menuStyle(theMenuID);
		sParseSectName = Profile::allSections().keys()
			[InputMap::menuSectionID(theMenuID)];
		fetchMenuLayoutProperties(
			Profile::getSectionProperties(InputMap::menuSectionID(theMenuID)),
			aMenuLayout);
		theMenuCacheEntry.layoutID = dropTo<u16>(
			getOrCreateMenuLayoutID(aMenuLayout));
		DBG_ASSERT(theMenuCacheEntry.layoutID < sMenuLayouts.size());
	}

	return sMenuLayouts[theMenuCacheEntry.layoutID];
}


static MenuAppearance getMenuAppearance(int theMenuID)
{
	MenuCacheEntry& theMenuCacheEntry = sMenuDrawCache[theMenuID];
	if( theMenuCacheEntry.appearanceID >= sMenuAppearances.size() )
	{
		const int theRootMenuID = InputMap::rootMenuOfMenu(theMenuID);
		MenuAppearance aMenuApp =
			(theRootMenuID != theMenuID)
				? getMenuAppearance(theRootMenuID)
				: sMenuAppearances[0];
		sParseSectName = Profile::allSections().keys()
			[InputMap::menuSectionID(theMenuID)];
		fetchBaseAppearanceProperties(
			Profile::getSectionProperties(InputMap::menuSectionID(theMenuID)),
			aMenuApp);
		theMenuCacheEntry.appearanceID = dropTo<u16>(
			getOrCreateBaseAppearanceID(aMenuApp));
		DBG_ASSERT(theMenuCacheEntry.appearanceID < sMenuAppearances.size());
	}

	return sMenuAppearances[theMenuCacheEntry.appearanceID];
}


static MenuItemAppearance getMenuItemAppearance(
	int theMenuID,
	EMenuItemDrawState theDrawState)
{
	MenuCacheEntry& theMenuCacheEntry = sMenuDrawCache[theMenuID];
	int anAppID = theMenuCacheEntry.itemAppearanceID[theDrawState];
	if( size_t(anAppID) >= sMenuItemAppearances.size() )
	{
		const int theRootMenuID = InputMap::rootMenuOfMenu(theMenuID);
		MenuItemAppearance anItemApp =
			(theRootMenuID != theMenuID)
				? getMenuItemAppearance(theRootMenuID, theDrawState)
				: sMenuItemAppearances[theDrawState];
		sParseSectName = Profile::allSections().keys()
			[InputMap::menuSectionID(theMenuID)];
		fetchItemAppearanceProperties(
			Profile::getSectionProperties(InputMap::menuSectionID(theMenuID)),
			anItemApp, theDrawState);
		anAppID = getOrCreateItemAppearanceID(anItemApp);
		theMenuCacheEntry.itemAppearanceID[theDrawState] =
			dropTo<u16>(anAppID);
		DBG_ASSERT(size_t(anAppID) < sMenuItemAppearances.size());
	}

	return sMenuItemAppearances[anAppID];
}


static WindowAlphaInfo getMenuAlphaInfo(int theMenuID)
{
	MenuCacheEntry& theMenuCacheEntry = sMenuDrawCache[theMenuID];
	if( theMenuCacheEntry.alphaInfoID >= sMenuAlphaInfo.size() )
	{
		const int theRootMenuID = InputMap::rootMenuOfMenu(theMenuID);
		WindowAlphaInfo anAlphaInfo =
			(theRootMenuID != theMenuID)
				? getMenuAlphaInfo(theRootMenuID)
				: sMenuAlphaInfo[0];
		sParseSectName = Profile::allSections().keys()
			[InputMap::menuSectionID(theMenuID)];
		fetchAlphaFadeProperties(
			Profile::getSectionProperties(InputMap::menuSectionID(theMenuID)),
			anAlphaInfo);
		theMenuCacheEntry.alphaInfoID = dropTo<u16>(
			getOrCreateAlphaInfoID(anAlphaInfo));
		DBG_ASSERT(theMenuCacheEntry.alphaInfoID < sMenuAlphaInfo.size());
	}

	return sMenuAlphaInfo[theMenuCacheEntry.alphaInfoID];
}


static POINT hotspotToPoint(
	const Hotspot& theHotspot, const SIZE& theTargetSize)
{
	POINT result;
	result.x =
		LONG(u16ToRangeVal(theHotspot.x.anchor, theTargetSize.cx)) +
		LONG(theHotspot.x.offset * gUIScale);
	result.y =
		LONG(u16ToRangeVal(theHotspot.y.anchor, theTargetSize.cy)) +
		LONG(theHotspot.y.offset * gUIScale);
	return result;
}


static void eraseRect(DrawData& dd, const RECT& theRect)
{
	const MenuAppearance& app = getMenuAppearance(dd.menuID);
	COLORREF oldColor = SetDCBrushColor(dd.hdc, app.transColor);
	HBRUSH hBrush = (HBRUSH)GetCurrentObject(dd.hdc, OBJ_BRUSH);
	FillRect(dd.hdc, &theRect, hBrush);
	SetDCBrushColor(dd.hdc, oldColor);
}


static void drawBitmapIcon(
	DrawData& dd, const BitmapIcon& theIcon, const RECT& theRect)
{
	DBG_ASSERT(theIcon.image && sBitmapDrawSrc);
	HBITMAP hOldBitmap = NULL;

	POINT oldOrg = {0, 0};
	int oldMode = 0;
	const bool needShrink =
		theIcon.size.cx > theRect.right - theRect.left ||
		theIcon.size.cy > theRect.bottom - theRect.top;
	if( needShrink )
	{
		oldMode = SetStretchBltMode(dd.hdc, HALFTONE);
		SetBrushOrgEx(dd.hdc, 0, 0, &oldOrg);
	}

	if( !theIcon.mask )
	{
		hOldBitmap = (HBITMAP)
			SelectObject(sBitmapDrawSrc, theIcon.image);
		StretchBlt(dd.hdc,
				   theRect.left, theRect.top,
				   theRect.right - theRect.left,
				   theRect.bottom - theRect.top,
				   sBitmapDrawSrc,
				   0, 0, theIcon.size.cx, theIcon.size.cy,
				   SRCCOPY);
	}
	else
	{
		// Draw 1-bit mask with SRCAND, which will overwrite any pixels in
		// destination that are (0) in the mask to be all-black (0) while
		// leaving the other pixels (white (1) in the mask) in dest as-is.
		// Need to make sure 0 and 1 in the 1-bit image map to literal black
		// and white first, which map to dest DC's background and text colors.
		hOldBitmap = (HBITMAP)
			SelectObject(sBitmapDrawSrc, theIcon.mask);
		SetBkColor(dd.hdc, RGB(255, 255, 255));
		SetTextColor(dd.hdc, RGB(0, 0, 0));
		StretchBlt(dd.hdc,
				   theRect.left, theRect.top,
				   theRect.right - theRect.left,
				   theRect.bottom - theRect.top,
				   sBitmapDrawSrc,
				   0, 0, theIcon.size.cx, theIcon.size.cy,
				   SRCAND);

		// Draw image using SRCPAINT (OR) to mask out transparent pixels
		// Black (0) source (was maskColor) | any dest = keep dest color
		// Color source | black (0) dest (masked via above) = icon color
		SelectObject(sBitmapDrawSrc, theIcon.image);
		StretchBlt(dd.hdc,
				   theRect.left, theRect.top,
				   theRect.right - theRect.left,
				   theRect.bottom - theRect.top,
				   sBitmapDrawSrc,
				   0, 0, theIcon.size.cx, theIcon.size.cy,
				   SRCPAINT);
	}

	// Cleanup
	SelectObject(sBitmapDrawSrc, hOldBitmap);
	if( needShrink )
	{
		SetBrushOrgEx(dd.hdc, oldOrg.x, oldOrg.y, NULL);
		SetStretchBltMode(dd.hdc, oldMode);
	}
}


static void initCopiedBitmapIcon(DrawData& dd, CopiedBitmapIcon& theIcon)
{
	DBG_ASSERT(theIcon.hotspotID);
	theIcon.initialized = true;
	theIcon.valid = false;
	theIcon.updated = false;
	const Hotspot& aCopySrcHotspot =
		HotspotMap::getHotspot(theIcon.hotspotID);
	if( aCopySrcHotspot.w == 0 || aCopySrcHotspot.h == 0 )
		return;
	if( !HotspotMap::isValidHotspotID(theIcon.hotspotID) )
		return;
	const double aHotspotScale = HotspotMap::hotspotScale(theIcon.hotspotID);
	const int anIconSizeX =
		int(aCopySrcHotspot.w * aHotspotScale * gUIScale + 0.5);
	const int anIconSizeY =
		int(aCopySrcHotspot.h * aHotspotScale * gUIScale + 0.5);
	if( theIcon.image &&
		(theIcon.size.cx != anIconSizeX || theIcon.size.cy != anIconSizeY) )
	{
		DeleteObject(theIcon.image);
		theIcon.image = null;
		// When an icon size has changed, need to reset cache data and redraw
		sCopiedIconResetNeeded = true;
	}
	theIcon.targetTL = hotspotToPoint(aCopySrcHotspot, dd.targetSize);
	theIcon.size.cx = LONG(anIconSizeX);
	theIcon.size.cy = LONG(anIconSizeY);
	// Hotspot is centered, so offset left/top by half box size
	theIcon.targetTL.x -= anIconSizeX / 2;
	theIcon.targetTL.y -= anIconSizeY / 2;
	theIcon.valid = true;
}


static void updateCopiedBitmapIcon(
	DrawData& dd,
	HDC hCaptureDC,
	const POINT& theCaptureOffset,	
	CopiedBitmapIcon& theIcon)
{
	if( !hCaptureDC )
		return;

	theIcon.updated = false;
	if( !theIcon.initialized )
		initCopiedBitmapIcon(dd, theIcon);
	if( !theIcon.valid )
		return;
	DBG_ASSERT(sBitmapDrawSrc);

	if( !theIcon.image )
	{
		theIcon.image = CreateCompatibleBitmap(
			hCaptureDC, theIcon.size.cx, theIcon.size.cy);
	}

	if( !WindowManager::targetReadyToCopy(theIcon.targetTL, theIcon.size) )
		return;

	// Borrow sBitmapDrawSrc as a destination HDC in this case,
	// with hCaptureDC as the source HDC
	HBITMAP hOldBitmap = (HBITMAP)
		SelectObject(sBitmapDrawSrc, theIcon.image);
	BitBlt(
		sBitmapDrawSrc, 0, 0, theIcon.size.cx, theIcon.size.cy,
		hCaptureDC,
		theIcon.targetTL.x + theCaptureOffset.x,
		theIcon.targetTL.y + theCaptureOffset.y,
		SRCCOPY);
	SelectObject(sBitmapDrawSrc, hOldBitmap);
	theIcon.updated = true;
}


static void drawCopiedBitmapIcon(
	DrawData& dd,
	const CopiedBitmapIcon& theIcon,
	const CopyRectRequest& theCopyRequest)
{
	DBG_ASSERT(theIcon.updated);
	DBG_ASSERT(sBitmapDrawSrc);

	int aDstL = theCopyRequest.dstL;
	int aDstT = theCopyRequest.dstT;
	int aDstW = theCopyRequest.dstW;
	int aDstH = theCopyRequest.dstH;
	int aSrcW = theIcon.size.cx;
	int aSrcH = theIcon.size.cy;


	DBG_ASSERT(sClipRegion);
	SetRectRgn(sClipRegion,
		theCopyRequest.clipRect.left, theCopyRequest.clipRect.top,
		theCopyRequest.clipRect.right, theCopyRequest.clipRect.bottom);
	SelectClipRgn(dd.hdc, sClipRegion);

	// Stretch (or shrink) but maintain aspect ratio as long as icon is larger
	// than DstW/H or notably smaller than innerDstW/H (which is 0 in cases
	// where expansion is not allowed - i.e. destination is not a rectangle).
	// Otherwise just draw centered.
	const bool needShrink = aSrcW > aDstW + 1 || aSrcH > aDstH + 1;
	const bool needExpand = !needShrink &&
		 aSrcW < int(theCopyRequest.innerDstW * 0.9f)  &&
		 aSrcH < int(theCopyRequest.innerDstH * 0.9f);

	if( !needShrink && !needExpand )
	{
		HBITMAP hOldBitmap = (HBITMAP)
			SelectObject(sBitmapDrawSrc, theIcon.image);
		BitBlt(dd.hdc,
			aDstL + (aDstW - aSrcW) / 2,
			aDstT + (aDstH - aSrcH) / 2,
			aSrcW, aSrcH,
			sBitmapDrawSrc, 0, 0, SRCCOPY);
		SelectObject(sBitmapDrawSrc, hOldBitmap);
	}
	else
	{
		POINT oldOrg = {0, 0};
		int oldMode = 0;
		if( needExpand )
		{
			aDstL += (aDstW - theCopyRequest.innerDstW) / 2;
			aDstT += (aDstH - theCopyRequest.innerDstH) / 2;
			aDstW = theCopyRequest.innerDstW;
			aDstH = theCopyRequest.innerDstH;
		}
		else if( needShrink )
		{
			oldMode = SetStretchBltMode(dd.hdc, HALFTONE);
			SetBrushOrgEx(dd.hdc, 0, 0, &oldOrg);
		}

		const double aSrcAspectRatio = double(aSrcW) / aSrcH;
		const double aDstAspectRatio = double(aDstW) / aDstH;

		if( aSrcAspectRatio > aDstAspectRatio )
		{
			// Fit height and center horizontally
			const int aPrevDestH = aDstH;
			aDstH = min(aDstH, int(aDstW / aSrcAspectRatio));
			aDstT += (aPrevDestH - aDstH) / 2;
		}
		else if( aSrcAspectRatio < aDstAspectRatio )
		{
			// Fit width and center vertically
			const int aPrevDestW = aDstW;
			aDstW = min(aDstW, int(aDstH * aSrcAspectRatio));
			aDstL += (aPrevDestW - aDstW) / 2;
		}

		HBITMAP hOldBitmap = (HBITMAP)
			SelectObject(sBitmapDrawSrc, theIcon.image);
		StretchBlt(dd.hdc, aDstL, aDstT, aDstW, aDstH,
			sBitmapDrawSrc, 0, 0, aSrcW, aSrcH, SRCCOPY);
		SelectObject(sBitmapDrawSrc, hOldBitmap);

		if( needShrink )
		{
			SetBrushOrgEx(dd.hdc, oldOrg.x, oldOrg.y, NULL);
			SetStretchBltMode(dd.hdc, oldMode);
		}
	}

	// Reset clipping
	SelectClipRgn(dd.hdc, NULL);
}


static void drawBGRect(
	DrawData& dd, const MenuItemAppearance& theApp, const RECT& theRect)
{
	DBG_ASSERT(theApp.borderPen);
	SelectObject(dd.hdc, theApp.borderPen);
	SetDCBrushColor(dd.hdc, theApp.baseColor);

	Rectangle(dd.hdc,
		theRect.left, theRect.top,
		theRect.right + (theApp.borderSize ? 0 : 1),
		theRect.bottom + (theApp.borderSize ? 0 : 1));
}


static void drawBGRndRect(
	DrawData& dd, const MenuItemAppearance& theApp, const RECT& theRect)
{
	DBG_ASSERT(theApp.borderPen);
	SelectObject(dd.hdc, theApp.borderPen);
	SetDCBrushColor(dd.hdc, theApp.baseColor);

	int aRadius = getMenuAppearance(dd.menuID).radius;
	aRadius = min<int>(aRadius, (theRect.right - theRect.left) * 3 / 4);
	aRadius = min<int>(aRadius, (theRect.bottom - theRect.top) * 3 / 4);

	RoundRect(dd.hdc,
		theRect.left, theRect.top,
		theRect.right + (theApp.borderSize ? 0 : 1),
		theRect.bottom + (theApp.borderSize ? 0 : 1),
		aRadius, aRadius);
}


static void drawBGBitmap(
	DrawData& dd, const MenuItemAppearance& theApp, const RECT& theRect)
{
	if( theApp.bitmapIconID == 0 )
	{
		drawBGRect(dd, theApp, theRect);
		return;
	}

	DBG_ASSERT(theApp.bitmapIconID < sBitmapIcons.size());
	drawBitmapIcon(dd, sBitmapIcons[theApp.bitmapIconID], theRect);
}


static void drawBGCircle(
	DrawData& dd, const MenuItemAppearance& theApp, const RECT& theRect)
{
	DBG_ASSERT(theApp.borderPen);
	SelectObject(dd.hdc, theApp.borderPen);
	SetDCBrushColor(dd.hdc, theApp.baseColor);

	Ellipse(dd.hdc,
		theRect.left, theRect.top,
		theRect.right, theRect.bottom);
}


static void drawBGArrowL(
	DrawData& dd, const MenuItemAppearance& theApp, RECT theRect)
{
	DBG_ASSERT(theApp.borderPen);
	SelectObject(dd.hdc, theApp.borderPen);
	SetDCBrushColor(dd.hdc, theApp.baseColor);
	if( theApp.borderSize > 0 )
	{
		InflateRect(&theRect,
			-theApp.borderSize / 2 - 1, -theApp.borderSize / 2 - 1);
	}

	POINT points[3];
	points[0].x = theRect.right;
	points[0].y = theRect.top;
	points[1].x = theRect.right;
	points[1].y = theRect.bottom;
	points[2].x = theRect.left;
	points[2].y = (theRect.top + theRect.bottom) / 2;
	Polygon(dd.hdc, points, 3);
}


static void drawBGArrowR(
	DrawData& dd, const MenuItemAppearance& theApp, RECT theRect)
{
	DBG_ASSERT(theApp.borderPen);
	SelectObject(dd.hdc, theApp.borderPen);
	SetDCBrushColor(dd.hdc, theApp.baseColor);
	if( theApp.borderSize > 0 )
	{
		InflateRect(&theRect,
			-theApp.borderSize / 2 - 1, -theApp.borderSize / 2 - 1);
	}

	POINT points[3];
	points[0].x = theRect.left;
	points[0].y = theRect.top;
	points[1].x = theRect.left;
	points[1].y = theRect.bottom;
	points[2].x = theRect.right;
	points[2].y = (theRect.top + theRect.bottom) / 2;
	Polygon(dd.hdc, points, 3);
}


static void drawBGArrowU(
	DrawData& dd, const MenuItemAppearance& theApp, RECT theRect)
{
	DBG_ASSERT(theApp.borderPen);
	SelectObject(dd.hdc, theApp.borderPen);
	SetDCBrushColor(dd.hdc, theApp.baseColor);
	if( theApp.borderSize > 0 )
	{
		InflateRect(&theRect,
			-theApp.borderSize / 2 - 1, -theApp.borderSize / 2 - 1);
	}

	POINT points[3];
	points[0].x = theRect.left;
	points[0].y = theRect.bottom;
	points[1].x = theRect.right;
	points[1].y = theRect.bottom;
	points[2].x = (theRect.left + theRect.right) / 2;
	points[2].y = theRect.top;
	Polygon(dd.hdc, points, 3);
}


static void drawBGArrowD(
	DrawData& dd, const MenuItemAppearance& theApp, RECT theRect)
{
	DBG_ASSERT(theApp.borderPen);
	SelectObject(dd.hdc, theApp.borderPen);
	SetDCBrushColor(dd.hdc, theApp.baseColor);
	if( theApp.borderSize > 0 )
	{
		InflateRect(&theRect,
			-theApp.borderSize / 2 - 1, -theApp.borderSize / 2 - 1);
	}

	POINT points[3];
	points[0].x = theRect.left;
	points[0].y = theRect.top;
	points[1].x = theRect.right;
	points[1].y = theRect.top;
	points[2].x = (theRect.left + theRect.right) / 2;
	points[2].y = theRect.bottom;
	Polygon(dd.hdc, points, 3);
}


static void drawMenuItemBG(
	DrawData& dd,
	const MenuAppearance& theMenuApp,
	const MenuItemAppearance& theItemApp,
	const RECT& theRect)
{
	switch(theMenuApp.itemType)
	{
	case eMenuItemType_Rect:	drawBGRect(dd, theItemApp, theRect);	break;
	case eMenuItemType_RndRect:	drawBGRndRect(dd, theItemApp, theRect);	break;
	case eMenuItemType_Bitmap:	drawBGBitmap(dd, theItemApp, theRect);	break;
	case eMenuItemType_Circle:	drawBGCircle(dd, theItemApp, theRect);	break;
	case eMenuItemType_ArrowL:	drawBGArrowL(dd, theItemApp, theRect);	break;
	case eMenuItemType_ArrowR:	drawBGArrowR(dd, theItemApp, theRect);	break;
	case eMenuItemType_ArrowU:	drawBGArrowU(dd, theItemApp, theRect);	break;
	case eMenuItemType_ArrowD:	drawBGArrowD(dd, theItemApp, theRect);	break;
	case eMenuItemType_Label:	/* no background drawn */				break;
	default: DBG_ASSERT(false && "Invalid Menu Item Type!");
	}
}


static LONG getMaxBorderSize(int theMenuID)
{
	int result = sMenuDrawCache[theMenuID].maxBorderSize;
	if( result < 0 )
	{
		result = 0;
		const MenuAppearance& menuApp = getMenuAppearance(theMenuID);
		if( menuApp.itemType == eMenuItemType_RndRect )
			result = menuApp.radius / 4;
		for(int i = 0; i < eMenuItemDrawState_Num; ++i)
		{
			result = max<int>(result,
				getMenuItemAppearance(theMenuID, EMenuItemDrawState(i))
					.borderSize);
		}
		sMenuDrawCache[theMenuID].maxBorderSize = dropTo<s16>(result);
	}

	return result;
}


static LONG getFontHeightToFit(
	HDC hdc,
	const std::wstring& theStr,
	const RECT& theClipRect,
	RECT* theTextRect,
	UINT theFormat)
{
	LONG result = 0; // 0 indicates base font is small enough

	// First check if base font will fit fine on its own
	RECT aCalcRect = theClipRect;

	// Shrink calc rect by expected padding first
	TEXTMETRIC tm;
	GetTextMetrics(hdc, &tm);
	InflateRect(&aCalcRect,
		-max<LONG>(kMinTextPaddingX, tm.tmHeight / kTextPaddingDivX),
		-max<LONG>(kMinTextPaddingY, tm.tmHeight / kTextPaddingDivY));
	RECT aFitRect = aCalcRect;

	// DT_SINGLELINE prevents DT_CALCRECT from calculating height
	theFormat &= ~DT_SINGLELINE;
	aCalcRect.bottom = aCalcRect.top;
	DrawText(hdc, theStr.c_str(), -1, &aCalcRect,
		theFormat | DT_CALCRECT | DT_NOPREFIX);
	if(	aCalcRect.left >= aFitRect.left &&
		aCalcRect.right <= aFitRect.right &&
		aCalcRect.top >= aFitRect.top &&
		aCalcRect.bottom <= aFitRect.bottom )
	{// No need for further testing
		if( theTextRect )
			*theTextRect = aCalcRect;
		return result;
	}

	// Base font is too big, need a smaller font size!
	LOGFONT aBaseFont;
	GetObject(GetCurrentObject(hdc, OBJ_FONT), sizeof(LOGFONT), &aBaseFont);
	// Use TEXTMETRIC instead of checking aBaseFont.lfHeight because
	// TEXTMETRIC.tmHeight is always a positive value in pixels but
	// aBaseFont.lfHeight can be a negative value of "logical units"
	GetTextMetrics(hdc, &tm);

	// Use binary search to find largest font that will still fit
	int low = kMinFontPixelHeight;
	int high = tm.tmHeight;
	while(low <= high)
	{
		int mid = low + (high - low) / 2;

		// Create font and measure text using test font size (mid)
		LOGFONT aFont = aBaseFont;
		aFont.lfWidth = 0;
		aFont.lfHeight = mid;
		HFONT hOldFont = (HFONT)SelectObject(hdc, CreateFontIndirect(&aFont));
		aCalcRect = theClipRect;
		GetTextMetrics(hdc, &tm);
		InflateRect(&aCalcRect,
			-max<LONG>(kMinTextPaddingX, tm.tmHeight / kTextPaddingDivX),
			-max<LONG>(kMinTextPaddingY, tm.tmHeight / kTextPaddingDivY));
		aFitRect = aCalcRect;
		aCalcRect.bottom = aCalcRect.top;
		DrawText(hdc, theStr.c_str(), -1, &aCalcRect,
			theFormat | DT_CALCRECT | DT_NOPREFIX);
		DeleteObject(SelectObject(hdc, hOldFont));

		// Update result (aka best fit size so far) and search range
		if( mid == kMinFontPixelHeight ||
			(aCalcRect.left >= aFitRect.left &&
			 aCalcRect.right <= aFitRect.right &&
			 aCalcRect.top >= aFitRect.top &&
			 aCalcRect.bottom <= aFitRect.bottom) )
		{
			result = mid;
			low = mid + 1;
			if( theTextRect )
				*theTextRect = aCalcRect;
		}
		else
		{
			high = mid - 1;
		}
	}

	return result;
}


static void initStringCacheEntry(
	DrawData& dd,
	const RECT& theRect,
	const std::wstring& theStr,
	const HFONT theBaseFontHandle,
	UINT theFormat,
	StringScaleCacheEntry& theCacheEntry)
{
	if( theCacheEntry.width > 0 )
		return; // already initialized!

	// This will not only check if an alternate font size is needed, but
	// also calculate drawn width and height for given string, which
	// can be used to calculate offsets for things like vertical justify
	// when not using DT_SINGLELINE (meaning DT_VCENTER/_BOTTOM don't work).
	RECT aNeededRect = theRect;
	SelectObject(dd.hdc, theBaseFontHandle);
	HFONT aChosenFontHandle = NULL;
	if( LONG aFontHeight = getFontHeightToFit(
			dd.hdc, theStr, theRect, &aNeededRect, theFormat) )
	{// Use an alternate size of the font from sAutoSizedFonts

		// First see if already created an auto-sized font for this setup
		for(int i = 0, end = intSize(sAutoSizedFonts.size()); i < end; ++i)
		{
			if( sAutoSizedFonts[i].baseFontHandle == theBaseFontHandle &&
				sAutoSizedFonts[i].altSize == aFontHeight )
			{
				aChosenFontHandle = sAutoSizedFonts[i].handle;
				break;
			}
		}

		// If no font chosen yet, create a new indirect resized font
		if( !aChosenFontHandle )
		{
			++sCacheIncreaseCount;
			sAutoSizedFonts.push_back(ResizedFontInfo());
			sAutoSizedFonts.back().baseFontHandle = theBaseFontHandle;
			sAutoSizedFonts.back().altSize = aFontHeight;
			LOGFONT aNewLogFont;
			GetObject(theBaseFontHandle, sizeof(LOGFONT), &aNewLogFont);
			aNewLogFont.lfWidth = 0;
			aNewLogFont.lfHeight = aFontHeight;
			aChosenFontHandle = CreateFontIndirect(&aNewLogFont);
			sAutoSizedFonts.back().handle = aChosenFontHandle;
		}
	}
	else
	{// The base font is fine to use directly
		aChosenFontHandle = theBaseFontHandle;
	}

	DBG_ASSERT(aChosenFontHandle);
	theCacheEntry.fontHandle = aChosenFontHandle;
	theCacheEntry.width = u16(clamp(
		aNeededRect.right - aNeededRect.left, 1, 0xFFFF));
	theCacheEntry.height = u16(clamp(
		aNeededRect.bottom - aNeededRect.top, 1, 0xFFFF));
	SelectObject(dd.hdc, aChosenFontHandle);
	TEXTMETRIC tm;
	GetTextMetrics(dd.hdc, &tm);
	if( getMenuAppearance(dd.menuID).itemType != eMenuItemType_Label )
	{
		theCacheEntry.padX = dropTo<u16>(
			max<LONG>(kMinTextPaddingX, tm.tmHeight / kTextPaddingDivX));
		theCacheEntry.padY = dropTo<u16>(
			max<LONG>(kMinTextPaddingY, tm.tmHeight / kTextPaddingDivY));
	}
}


static void drawLabelString(
	DrawData& dd,
	RECT theRect,
	const std::wstring& theStr,
	const HFONT theBaseFontHandle,
	UINT theFormat,
	StringScaleCacheEntry& theCacheEntry)
{
	if( theStr.empty() )
		return;

	theFormat |= DT_NOPREFIX;

	// Initialize cache entry to get font, height, and padding
	initStringCacheEntry(
		dd, theRect, theStr, theBaseFontHandle, theFormat, theCacheEntry);

	// Subtract out padding to calculate final position
	InflateRect(&theRect, -theCacheEntry.padX, -theCacheEntry.padY);

	// Adjust vertical draw position manually when not using DT_SINGLELINE
	// (DT_VCENTER/BOTTOM only work natively when combined with DT_SINGLELINE)
	if( !(theFormat & DT_SINGLELINE) )
	{
		if( theFormat & DT_VCENTER )
		{
			theRect.top +=
				((theRect.bottom - theRect.top) -
				 theCacheEntry.height) / 2;
		}
		else if( theFormat & DT_BOTTOM )
		{
			theRect.top +=
				(theRect.bottom - theRect.top) - theCacheEntry.height;
		}
	}

	// Draw label based on cache entry's fields
	if( theCacheEntry.width > 0 )
	{
		SelectObject(dd.hdc, theCacheEntry.fontHandle);
		DrawText(dd.hdc, theStr.c_str(), -1, &theRect, theFormat);
	}
}


static void initializeLabelDrawCacheEntry(
	DrawData& dd,
	LabelDrawCacheEntry& theCacheEntry,
	const std::string& theLabel,
	bool ignoreRangeSuffix = false)
{
	DBG_ASSERT(theCacheEntry.type == eMenuItemLabelType_Unknown);
	if( theLabel.empty() )
	{
		theCacheEntry.type = eMenuItemLabelType_Empty;
		return;
	}

	LabelIcon* aLabelIcon = sLabelIcons.find(theLabel);

	if( aLabelIcon && aLabelIcon->valid &&
		aLabelIcon->copyFromTarget && dd.useCopyIcons )
	{
		// Copy-from-target rect icon
		int anID = 1;
		for(int end = intSize(sCopiedIcons.size()); anID < end; ++anID)
		{
			if( sCopiedIcons[anID].hotspotID == aLabelIcon->hotspotID )
			{
				theCacheEntry.type = eMenuItemLabelType_CopyRect;
				theCacheEntry.copyIconID = dropTo<u16>(anID);
				return;
			}
		}
		sCopiedIcons.push_back(CopiedBitmapIcon());
		sCopiedIcons.back().hotspotID = aLabelIcon->hotspotID;
		initCopiedBitmapIcon(dd, sCopiedIcons.back());
		if( sCopiedIcons.back().valid )
		{
			theCacheEntry.type = eMenuItemLabelType_CopyRect;
			theCacheEntry.copyIconID = dropTo<u16>(anID);
			return;
		}
		if( sCopiedIcons.back().size.cx == 0 ||
			sCopiedIcons.back().size.cy == 0 )
		{
			logError("Copy-from-screen label '%s' set to hotspot '%s' "
				"which has 0 for width or height, so nothing to copy!",
				theLabel.c_str(),
				HotspotMap::hotspotLabel(aLabelIcon->hotspotID));
			aLabelIcon->hotspotID = 0; // prevent repeat of this error
		}
	}

	if(  aLabelIcon && aLabelIcon->valid && !aLabelIcon->copyFromTarget )
	{// Bitmap icon
		theCacheEntry.type = eMenuItemLabelType_Bitmap;
		theCacheEntry.bitmapIconID = aLabelIcon->bitmapIconID;
	}

	// Possibly a range of icons using a label like "Hotbar1-4"
	if( !ignoreRangeSuffix )
	{
		int aRangeStartIdx, aRangeEndIdx;
		std::string aLabelBaseName;
		if( fetchRangeSuffix(
				theLabel, aLabelBaseName,
				aRangeStartIdx, aRangeEndIdx) &&
			aRangeEndIdx > aRangeStartIdx )
		{
			theCacheEntry.type = eMenuItemLabelType_MultiIcon;
			LONG aSrcWidth = 0;
			LONG aSrcHeight = 0;
			theCacheEntry.multiIcon.dstWidth = 0;
			theCacheEntry.subLabels.clear();
			for(int i = aRangeStartIdx; i <= aRangeEndIdx; ++i)
			{
				const std::string& anIntStr = toString(i);
				LabelDrawCacheEntry anIconEntry;
				initializeLabelDrawCacheEntry(
					dd, anIconEntry, aLabelBaseName + anIntStr, true);
				switch(anIconEntry.type)
				{
				case eMenuItemLabelType_Bitmap:
					theCacheEntry.subLabels.push_back(anIconEntry);
					aSrcWidth +=
						sBitmapIcons[anIconEntry.bitmapIconID].size.cx;
					aSrcHeight = max(aSrcHeight,
						sBitmapIcons[anIconEntry.bitmapIconID].size.cy);
					break;
				case eMenuItemLabelType_CopyRect:
					theCacheEntry.subLabels.push_back(anIconEntry);
					aSrcWidth +=
						sCopiedIcons[anIconEntry.copyIconID].size.cx;
					aSrcHeight = max(aSrcHeight,
						sCopiedIcons[anIconEntry.copyIconID].size.cy);
					break;
				default:
					// ALL must be valid icons or multi-icon doesn't work
					theCacheEntry.type = eMenuItemLabelType_String;
					theCacheEntry.str = StringScaleCacheEntry();
					std::vector<LabelDrawCacheEntry>().swap(
						theCacheEntry.subLabels);
					return;
				}
			}
			theCacheEntry.multiIcon.srcWidth = dropTo<u16>(aSrcWidth);
			theCacheEntry.multiIcon.srcHeight = dropTo<u16>(aSrcHeight);
			if( !theCacheEntry.subLabels.empty() &&
				theCacheEntry.multiIcon.srcWidth &&
				theCacheEntry.multiIcon.srcHeight )
			{ return; }
		}
	}

	// Normal string label
	theCacheEntry.type = eMenuItemLabelType_String;
	theCacheEntry.str = StringScaleCacheEntry();
}


static void drawMenuItemLabel(
	DrawData& dd,
	const RECT& theDrawRect,
	int theRectIdx,
	const std::string& theLabel,
	const MenuAppearance& theMenuApp,
	const MenuItemAppearance& theItemApp,
	int theCurrBorderSize, int theBaseBorderSize, int theMaxBorderSize,
	int theCacheEntryID, int theMultiIconIdx = -1)
{
	DBG_ASSERT(
		size_t(theCacheEntryID) < sMenuDrawCache[dd.menuID].labelCache.size());
	LabelDrawCacheEntry& theCacheEntry = theMultiIconIdx >= 0
		? sMenuDrawCache[dd.menuID].labelCache[theCacheEntryID]
			.subLabels[theMultiIconIdx]
		: sMenuDrawCache[dd.menuID].labelCache[theCacheEntryID];
	if( theCacheEntry.type == eMenuItemLabelType_Unknown )
		initializeLabelDrawCacheEntry(dd, theCacheEntry, theLabel);
	DBG_ASSERT(theCacheEntry.type != eMenuItemLabelType_Unknown);

	// Track draw count for each destination rect for this overlay
	OverlayPaintState& ps = sOverlayPaintStates[dd.overlayID];
	if( ps.rectDrawCount.size() != ps.rects.size() )
		ps.rectDrawCount.resize(ps.rects.size());
	DBG_ASSERT(size_t(theRectIdx) < ps.rects.size());
	if( theMultiIconIdx < 0 )
		++ps.rectDrawCount[theRectIdx];

	if( theCacheEntry.type == eMenuItemLabelType_String )
	{
		SetTextColor(dd.hdc, theItemApp.labelColor);
		SetBkColor(dd.hdc, theItemApp.baseColor);
		RECT aStrRect = theDrawRect;
		UINT aHorizFlag = DT_CENTER;
		UINT aVertFlag = DT_VCENTER;
		if( theMenuApp.itemType == eMenuItemType_Label )
		{// Use menu alignment for label alignment as well
			switch(getMenuLayout(dd.menuID).alignmentX)
			{
			case eAlignment_Min:	aHorizFlag = DT_LEFT;	break;
			case eAlignment_Center:	aHorizFlag = DT_CENTER;	break;
			case eAlignment_Max:	aHorizFlag = DT_RIGHT;	break;
			}
			switch(getMenuLayout(dd.menuID).alignmentY)
			{
			case eAlignment_Min:	aVertFlag = DT_TOP;		break;
			case eAlignment_Center:	aVertFlag = DT_VCENTER;	break;
			case eAlignment_Max:	aVertFlag = DT_BOTTOM;	break;
			}
		}
		else if( theMaxBorderSize > 0 )
		{
			InflateRect(&aStrRect, -theMaxBorderSize, -theMaxBorderSize);
		}
		drawLabelString(dd, aStrRect, widen(theLabel),
			sFonts[theMenuApp.fontID].handle,
			DT_WORDBREAK | aHorizFlag | aVertFlag,
			theCacheEntry.str);
	}
	else if( theCacheEntry.type == eMenuItemLabelType_Bitmap )
	{
		DBG_ASSERT(theCacheEntry.bitmapIconID < sBitmapIcons.size());
		BitmapIcon& anIcon = sBitmapIcons[theCacheEntry.bitmapIconID];
		DBG_ASSERT(anIcon.image);

		const bool shouldClipOutBorder =
			theCurrBorderSize > 0 &&
			theMenuApp.itemType != eMenuItemType_Bitmap;
		
		if( shouldClipOutBorder )
		{// Clip to within border
			RECT aClipRect =
				sOverlayPaintStates[dd.overlayID].rects[theRectIdx];
			InflateRect(&aClipRect, -theCurrBorderSize, -theCurrBorderSize);
			DBG_ASSERT(sClipRegion);
			SetRectRgn(sClipRegion,
				aClipRect.left, aClipRect.top,
				aClipRect.right, aClipRect.bottom);
			SelectClipRgn(dd.hdc, sClipRegion);
		}

		// Draw the bitmap icon itself
		drawBitmapIcon(dd, anIcon, theDrawRect);

		// Cleanup
		if( shouldClipOutBorder )
			SelectClipRgn(dd.hdc, NULL);
	}
	else if( theCacheEntry.type == eMenuItemLabelType_CopyRect )
	{
		// Request the copied bitmap be refreshed/created/drawn ASAP
		CopyRectRequest aCopyRequest;
		aCopyRequest.dstL = theDrawRect.left;
		aCopyRequest.dstT = theDrawRect.top;
		aCopyRequest.dstW = theDrawRect.right - theDrawRect.left;
		aCopyRequest.dstH = theDrawRect.bottom - theDrawRect.top;
		aCopyRequest.clipRect =
			sOverlayPaintStates[dd.overlayID].rects[theRectIdx];
		InflateRect(&aCopyRequest.clipRect,
			-theCurrBorderSize, -theCurrBorderSize);
		if( theMenuApp.itemType == eMenuItemType_Rect ||
			theMenuApp.itemType == eMenuItemType_Label )
		{
			aCopyRequest.innerDstW = aCopyRequest.dstW - theBaseBorderSize * 2;
			aCopyRequest.innerDstH = aCopyRequest.dstH - theBaseBorderSize * 2;
		}
		aCopyRequest.overlayID = dropTo<u16>(dd.overlayID);
		aCopyRequest.menuID = dropTo<u16>(dd.menuID);
		aCopyRequest.rectIdx = dropTo<u16>(theRectIdx);
		aCopyRequest.labelCacheIdx = dropTo<u16>(theCacheEntryID);
		aCopyRequest.multiIconIdx = dropTo<s8>(theMultiIconIdx);
		std::vector<CopyRectRequest>& aCopyQueue = 
			sOverlayPaintStates[dd.overlayID].copyRectQueue;
		std::vector<CopyRectRequest>::iterator it = std::find(
			aCopyQueue.begin(), aCopyQueue.end(), aCopyRequest);
		if( it != aCopyQueue.end() )
		{
			it->lowPriority = false;
			it->drawCount = ps.rectDrawCount[theRectIdx];
		}
		else
		{
			aCopyRequest.lowPriority = false;
			aCopyRequest.drawCount = ps.rectDrawCount[theRectIdx];
			aCopyQueue.push_back(aCopyRequest);
		}
		sCopyIconPriorityLevel = 0;

		// Draw now if already have an bitmap cached
		DBG_ASSERT(size_t(theCacheEntry.copyIconID) < sCopiedIcons.size());
		if( sCopiedIcons[theCacheEntry.copyIconID].updated )
		{
			drawCopiedBitmapIcon(dd,
				sCopiedIcons[theCacheEntry.copyIconID],
				aCopyRequest);
		}
	}
	else if( theCacheEntry.type == eMenuItemLabelType_MultiIcon )
	{
		DBG_ASSERT(!theCacheEntry.subLabels.empty());
		DBG_ASSERT(theCacheEntry.multiIcon.srcWidth > 0);
		DBG_ASSERT(theCacheEntry.multiIcon.srcHeight > 0);
		// Multi-icons always draw to the inner rect (at base border size) only
		RECT aRect;
		aRect.left = theDrawRect.left + theBaseBorderSize;
		aRect.top = theDrawRect.top + theBaseBorderSize;
		aRect.right = theDrawRect.right - theBaseBorderSize;
		aRect.bottom = theDrawRect.bottom - theBaseBorderSize;
		if( aRect.right <= aRect.left ||
			aRect.bottom <= aRect.top )
		{ return; }

		if( theCacheEntry.multiIcon.dstWidth == 0 )
		{
			// Calculate true dest width to get icons adjacent and centered
			// Treat as a single wide bitmap and calculate where it would draw
			const int aSrcW = theCacheEntry.multiIcon.srcWidth;
			const int aSrcH = theCacheEntry.multiIcon.srcHeight;
			int aDstW = aRect.right - aRect.left;
			int aDstH = aRect.bottom - aRect.top;
			if( theMenuApp.itemType != eMenuItemType_Rect &&
				theMenuApp.itemType != eMenuItemType_Label )
			{// Don't expand to fill inner rect for non-rect-shaped menu items
				aDstW = min(aDstW, aSrcW);
				aDstH = min(aDstH, aSrcH);
			}
			const double aSrcAspectRatio = double(aSrcW) / aSrcH;
			const double aDstAspectRatio = double(aDstW) / aDstH;
			if( aSrcAspectRatio < aDstAspectRatio )
				aDstW = min(aDstW, int(aDstH * aSrcAspectRatio));
			theCacheEntry.multiIcon.dstWidth = aDstW;
		}
		const LONG aTotalSrcWidth = theCacheEntry.multiIcon.srcWidth;
		const LONG aDestWidth = theCacheEntry.multiIcon.dstWidth;
		aRect.left = (aRect.left + aRect.right - aDestWidth) / 2;
		aRect.right = aRect.left;
		for(int i = 0, end = intSize(theCacheEntry.subLabels.size());
			i < end; ++i)
		{
			LabelDrawCacheEntry& anIconEntry = theCacheEntry.subLabels[i];
			const int aSrcWidth = anIconEntry.type == eMenuItemLabelType_Bitmap
				? sBitmapIcons[anIconEntry.bitmapIconID].size.cx
				: sCopiedIcons[anIconEntry.copyIconID].size.cx;
			aRect.left = aRect.right;
			aRect.right += aSrcWidth * aDestWidth / aTotalSrcWidth;
			drawMenuItemLabel(dd, aRect, theRectIdx, theLabel,
				theMenuApp, theItemApp, 0, 0, 0, theCacheEntryID, i);
		}
	}
	// else if( theCacheEntry.type == eMenuItemLabelType_Empty ) return;
}


static void drawMenuTitle(
	DrawData& dd,
	const MenuAppearance& theMenuApp,
	const MenuLayout& theLayout,
	LabelDrawCacheEntry& theCacheEntry,
	int theTitleBottomY)
{
	OverlayPaintState& ps = sOverlayPaintStates[dd.overlayID];
	RECT aRect = ps.rects[0];
	if( theMenuApp.itemType == eMenuItemType_RndRect && theMenuApp.radius )
	{
		aRect.left += LONG(theMenuApp.radius * 0.75);
		aRect.right -= LONG(theMenuApp.radius * 0.75);
	}
	aRect.bottom = theTitleBottomY;

	if( !dd.firstDraw )
		eraseRect(dd, aRect);
	const std::wstring& aWStr = widen(InputMap::menuLabel(dd.menuID));
	if( theCacheEntry.type == eMenuItemLabelType_Unknown )
	{
		theCacheEntry.type = eMenuItemLabelType_String;
		theCacheEntry.str = StringScaleCacheEntry();
	}

	UINT aFormat = DT_WORDBREAK | DT_BOTTOM;
	const EAlignment theAlignment = theLayout.alignmentX;
	switch(theAlignment)
	{
	case eAlignment_Min: aFormat |= DT_LEFT; break;
	case eAlignment_Center: aFormat |= DT_CENTER; break;
	case eAlignment_Max: aFormat |= DT_RIGHT; break;
	}

	const HFONT aFont = sFonts[theMenuApp.fontID].handle;
	initStringCacheEntry(dd, aRect, aWStr, aFont, aFormat, theCacheEntry.str);

	// Fill in padding margin around text with titleBG (border) color
	RECT aBGRect = aRect;
	if( theAlignment == eAlignment_Center )
	{
		aBGRect.left =
			((ps.rects[0].left + ps.rects[0].right) / 2) -
			(theCacheEntry.str.width / 2) - theCacheEntry.str.padX;
	}
	else if( theAlignment == eAlignment_Max )
	{
		aBGRect.left =
			aRect.right - theCacheEntry.str.width - theCacheEntry.str.padX * 2;
	}
	aBGRect.right = aBGRect.left +
		theCacheEntry.str.width + theCacheEntry.str.padX * 2;
	aBGRect.top = aBGRect.bottom -
		theCacheEntry.str.height - theCacheEntry.str.padY * 2;

	const MenuItemAppearance& theTitleApp =
		getMenuItemAppearance(dd.menuID, eMenuItemDrawState_Normal);
	COLORREF oldColor = SetDCBrushColor(dd.hdc, theTitleApp.borderColor);
	FillRect(dd.hdc, &aBGRect, (HBRUSH)GetCurrentObject(dd.hdc, OBJ_BRUSH));
	SetDCBrushColor(dd.hdc, oldColor);

	SetTextColor(dd.hdc, theMenuApp.titleColor);
	SetBkColor(dd.hdc, theTitleApp.borderColor);
	drawLabelString(dd, aRect, aWStr, aFont, aFormat, theCacheEntry.str);
}


static void drawMenuItem(
	DrawData& dd,
	int theRectIdx,
	int theItemIdx,
	const std::string& theLabel,
	int theCacheEntryID)
{
	// Select appropriate appearance
	OverlayPaintState& ps = sOverlayPaintStates[dd.overlayID];
	const bool selected = theItemIdx == ps.selection && !ps.disabled;
	const bool flashing = theItemIdx == ps.flashing;
	if( selected && flashing )
		dd.itemDrawState = eMenuItemDrawState_FlashSelected;
	else if( flashing )
		dd.itemDrawState = eMenuItemDrawState_Flash;
	else if( selected )
		dd.itemDrawState = eMenuItemDrawState_Selected;
	else
		dd.itemDrawState = eMenuItemDrawState_Normal;
	const MenuAppearance& menuApp = getMenuAppearance(dd.menuID);
	const MenuItemAppearance& itemApp =
		getMenuItemAppearance(dd.menuID, dd.itemDrawState);

	// Background (usually a bordered rectangle)
	DBG_ASSERT(size_t(theRectIdx) < ps.rects.size());
	drawMenuItemBG(dd, menuApp, itemApp, ps.rects[theRectIdx]);

	// Label (usually word-wrapped and centered text)
	int aCurrBorderSize = itemApp.borderSize;
	if( menuApp.itemType == eMenuItemType_RndRect )
		aCurrBorderSize = max(aCurrBorderSize, menuApp.radius / 4);
	int aBaseBorderSize = aCurrBorderSize;
	if( dd.itemDrawState != eMenuItemDrawState_Normal )
	{
		const MenuItemAppearance& itemNormalApp =
			getMenuItemAppearance(dd.menuID, eMenuItemDrawState_Normal);
		aBaseBorderSize = itemNormalApp.borderSize;
		if( menuApp.itemType == eMenuItemType_RndRect )
			aBaseBorderSize = max(aBaseBorderSize, menuApp.radius / 4);
	}
	drawMenuItemLabel(
		dd,
		ps.rects[theRectIdx],
		theRectIdx,
		theLabel,
		menuApp, itemApp,
		aCurrBorderSize,
		aBaseBorderSize,
		getMaxBorderSize(dd.menuID),
		theCacheEntryID);
}


static void drawBasicMenu(DrawData& dd)
{
	OverlayPaintState& ps = sOverlayPaintStates[dd.overlayID];
	const MenuLayout& layout = getMenuLayout(dd.menuID);
	const MenuAppearance& menuApp = getMenuAppearance(dd.menuID);
	const int aPrevSelection = ps.selection;
	ps.selection = dropTo<u16>(Menus::selectedItem(dd.menuID));
	const bool wasDisabled = ps.disabled;
	ps.disabled = gDisabledOverlays.test(dd.overlayID);
	const int anItemCount = intSize(ps.rects.size()) - 1;
	DBG_ASSERT(anItemCount == InputMap::menuItemCount(dd.menuID));
	const u8 hasTitle = layout.titleHeight > 0 ? 1 : 0;
	std::vector<LabelDrawCacheEntry>& labelCache =
		sMenuDrawCache[dd.menuID].labelCache;
	labelCache.resize(anItemCount + hasTitle);

	if( hasTitle && dd.firstDraw )
		drawMenuTitle(dd, menuApp, layout, labelCache[0], ps.rects[1].top);

	const bool flashingChanged = ps.flashing != ps.prevFlashing;
	const bool selectionChanged = ps.selection != aPrevSelection;
	const bool disabledChanged = ps.disabled != wasDisabled;
	const bool shouldRedrawAll =
		dd.firstDraw ||
		((layout.gapSizeX < 0 || layout.gapSizeY < 0) &&
			(flashingChanged || selectionChanged || disabledChanged));

	bool redrawSelectedItem = false;
	for(int itemIdx = 0; itemIdx < anItemCount; ++itemIdx)
	{
		if( ps.rects[itemIdx+1].right <= ps.rects[itemIdx+1].left ||
			ps.rects[itemIdx+1].bottom <= ps.rects[itemIdx+1].top )
		{ continue; }

		if( shouldRedrawAll ||
			(selectionChanged &&
				(itemIdx == aPrevSelection || itemIdx == ps.selection)) ||
			(disabledChanged && itemIdx == ps.selection) ||
			(flashingChanged &&
				(itemIdx == ps.prevFlashing || itemIdx == ps.flashing)) )
		{
			// Non-rect shapes may not fully overwrite previous drawing,
			if( !dd.firstDraw && menuApp.itemType != eMenuItemType_Rect )
				eraseRect(dd, ps.rects[itemIdx+1]);
			if( itemIdx == ps.selection && !ps.disabled &&
				(layout.gapSizeX < 0 || layout.gapSizeY < 0) )
			{// Make sure selection is drawn on top of other items
				redrawSelectedItem = true;
			}
			else
			{
				drawMenuItem(dd, itemIdx+1, itemIdx,
					InputMap::menuItemLabel(dd.menuID, itemIdx),
					itemIdx + hasTitle);
			}
		}
	}

	// Draw selected menu item last
	if( redrawSelectedItem &&
		ps.rects[ps.selection+1].right > ps.rects[ps.selection+1].left &&
		ps.rects[ps.selection+1].bottom > ps.rects[ps.selection+1].top )
	{
		drawMenuItem(dd, ps.selection+1, ps.selection,
			InputMap::menuItemLabel(dd.menuID, ps.selection),
			ps.selection + hasTitle);
	}

	ps.prevFlashing = ps.flashing;
}


static void drawSlotsMenu(DrawData& dd)
{
	OverlayPaintState& ps = sOverlayPaintStates[dd.overlayID];
	const MenuLayout& layout = getMenuLayout(dd.menuID);
	const MenuAppearance& menuApp = getMenuAppearance(dd.menuID);
	const int aPrevSelection = ps.selection;
	ps.selection = dropTo<u16>(Menus::selectedItem(dd.menuID));
	const bool wasDisabled = ps.disabled;
	ps.disabled = gDisabledOverlays.test(dd.overlayID);
	const int anItemCount = InputMap::menuItemCount(dd.menuID);
	const int aCompCount = layout.maxDisplayCount > 0
		? min<int>(layout.maxDisplayCount, anItemCount) : anItemCount;
	DBG_ASSERT(aCompCount == intSize(ps.rects.size()) -
		(layout.altLabelWidth ? 2 : 1));
	DBG_ASSERT(ps.selection < anItemCount);
	const u8 hasTitle = layout.titleHeight > 0 ? 1 : 0;
	std::vector<LabelDrawCacheEntry>& labelCache =
		sMenuDrawCache[dd.menuID].labelCache;
	labelCache.resize(anItemCount + hasTitle +
		(layout.altLabelWidth ? anItemCount : 0));

	if( hasTitle && dd.firstDraw )
		drawMenuTitle(dd, menuApp, layout, labelCache[0], ps.rects[1].top);

	const bool flashingChanged = ps.flashing != ps.prevFlashing;
	const bool selectionChanged = ps.selection != aPrevSelection;
	const bool disabledChanged = ps.disabled != wasDisabled;
	const bool shouldRedrawAll = dd.firstDraw || selectionChanged;

	// Draw alternate label for selected item off to the side
	if( layout.altLabelWidth &&
		(selectionChanged || shouldRedrawAll) )
	{
		const std::string& anAltLabel =
			InputMap::menuItemAltLabel(dd.menuID, ps.selection);
		const std::string& aPrevAltLabel = aPrevSelection < anItemCount
			? InputMap::menuItemAltLabel(dd.menuID, aPrevSelection)
			: std::string();
		if( anAltLabel.empty() && !aPrevAltLabel.empty() )
			eraseRect(dd, ps.rects.back());
		if( !anAltLabel.empty() )
		{
			dd.itemDrawState = eMenuItemDrawState_Normal;
			const MenuItemAppearance& itemApp =
				getMenuItemAppearance(dd.menuID, dd.itemDrawState);
			drawBGRect(dd, itemApp, ps.rects.back());
			drawMenuItemLabel(
				dd,
				ps.rects.back(),
				intSize(ps.rects.size())-1,
				anAltLabel,
				menuApp, itemApp,
				itemApp.borderSize,
				itemApp.borderSize,
				getMaxBorderSize(dd.menuID),
				anItemCount+ps.selection+hasTitle);
		}
	}

	// Make sure only flash top slot even if selection changes during flash
	if( ps.flashing != kInvalidID )
		ps.flashing = dropTo<u16>(ps.selection);

	// Draw in a wrapping fashion, starting with ps.selection+1 being drawn
	// just below the top slot, and ending when draw ps.selection last at top
	for(int compIdx = (1 % aCompCount),
		itemIdx = (ps.selection + 1) % anItemCount; /*until break*/;
		itemIdx = (itemIdx + 1) % anItemCount,
		compIdx = (compIdx + 1) % aCompCount)
	{
		const bool isSelection = compIdx == 0;
		if( isSelection )
			itemIdx = ps.selection;
		if( shouldRedrawAll ||
			(isSelection && (flashingChanged || disabledChanged)) )
		{
			if( !dd.firstDraw && menuApp.itemType != eMenuItemType_Rect )
				eraseRect(dd, ps.rects[compIdx+1]);
			drawMenuItem(dd, compIdx+1, itemIdx,
				InputMap::menuItemLabel(dd.menuID, itemIdx),
				itemIdx + hasTitle);
		}
		if( isSelection )
			break;
	}

	ps.prevFlashing = ps.flashing;
}


static void draw4DirMenu(DrawData& dd)
{
	OverlayPaintState& ps = sOverlayPaintStates[dd.overlayID];
	const MenuLayout& layout = getMenuLayout(dd.menuID);
	const MenuAppearance& menuApp = getMenuAppearance(dd.menuID);
	ps.selection = kInvalidID;
	const u8 hasTitle = layout.titleHeight > 0 ? 1 : 0;
	std::vector<LabelDrawCacheEntry>& labelCache =
		sMenuDrawCache[dd.menuID].labelCache;
	labelCache.resize(eCmdDir_Num + hasTitle);

	if( hasTitle && dd.firstDraw )
	{
		drawMenuTitle(dd,
			menuApp, layout, labelCache[0],
			ps.rects[1 + eCmdDir_Up].top);
	}

	for(int itemIdx = 0; itemIdx < eCmdDir_Num; ++itemIdx)
	{
		const ECommandDir aDir = ECommandDir(itemIdx);
		if( dd.firstDraw ||
			(ps.flashing != ps.prevFlashing &&
				(itemIdx == ps.prevFlashing || itemIdx == ps.flashing)) )
		{
			if( !dd.firstDraw && menuApp.itemType != eMenuItemType_Rect )
				eraseRect(dd, ps.rects[itemIdx+1]);
			drawMenuItem(dd, itemIdx+1, itemIdx,
				InputMap::menuDirLabel(dd.menuID, aDir),
				aDir + hasTitle);
		}
	}

	ps.prevFlashing = ps.flashing;
}


static void drawHighlightMenu(DrawData& dd)
{
	OverlayPaintState& ps = sOverlayPaintStates[dd.overlayID];

	// Title is not drawn for this menu style

	const MenuAppearance& menuApp = getMenuAppearance(dd.menuID);
	// Always draw as the selected item
	dd.itemDrawState = eMenuItemDrawState_Selected;
	MenuItemAppearance itemApp =
		getMenuItemAppearance(dd.menuID, dd.itemDrawState);
	if( !dd.firstDraw || itemApp.borderSize == 0 )
		eraseRect(dd, ps.rects[0]);

	if( itemApp.borderSize > 0 )
	{
		// Don't draw entire BG shape - just its border
		itemApp.baseColor = menuApp.transColor;
		drawMenuItemBG(dd, menuApp, itemApp, ps.rects[0]);
	}

	// Label is not drawn for this menu style
}


static void drawHUDElement(DrawData& dd)
{
	OverlayPaintState& ps = sOverlayPaintStates[dd.overlayID];

	// Title is not drawn for this menu style

	if( !dd.firstDraw )
		eraseRect(dd, ps.rects[0]);

	sMenuDrawCache[dd.menuID].labelCache.resize(1);
	drawMenuItem(dd, 0, 0, InputMap::menuItemLabel(dd.menuID, 0), 0);
}


static void drawHSGuide(DrawData& dd)
{
	OverlayPaintState& ps = sOverlayPaintStates[dd.overlayID];
	const MenuLayout& layout = getMenuLayout(dd.menuID);
	DBG_ASSERT(layout.style == eMenuStyle_HotspotGuide);
	const BitVector<512>& aHotspotsToShow = HotspotMap::enabledHotspots();

	if( !dd.firstDraw )
		eraseRect(dd, ps.rects[0]);

	const MenuAppearance& menuApp = getMenuAppearance(dd.menuID);
	const MenuItemAppearance& itemApp =
		getMenuItemAppearance(dd.menuID, eMenuItemDrawState_Normal);
	DBG_ASSERT(itemApp.borderPen);
	SelectObject(dd.hdc, itemApp.borderPen);
	SetDCBrushColor(dd.hdc, itemApp.baseColor);
	HBRUSH hBrush = (HBRUSH)GetCurrentObject(dd.hdc, OBJ_BRUSH);

	for(int aHotspotID = aHotspotsToShow.firstSetBit();
		aHotspotID < aHotspotsToShow.size();
		aHotspotID = aHotspotsToShow.nextSetBit(aHotspotID+1))
	{
		if( !HotspotMap::isValidHotspotID(aHotspotID) )
			continue;
		const POINT& aHotspotPos = hotspotToPoint(
			HotspotMap::getHotspot(aHotspotID), dd.targetSize);
		const RECT aDrawRect = {
			aHotspotPos.x - menuApp.baseRadius,
			aHotspotPos.y - menuApp.baseRadius,
			aHotspotPos.x + menuApp.baseRadius,
			aHotspotPos.y + menuApp.baseRadius };
		FillRect(dd.hdc, &aDrawRect, hBrush);
	}
}


static void drawSystemOverlay(DrawData& dd)
{
	OverlayPaintState& ps = sOverlayPaintStates[dd.overlayID];
	const MenuLayout& layout = getMenuLayout(dd.menuID);
	DBG_ASSERT(layout.style == eMenuStyle_System);

	if( ((sSystemBorderFlashTimer / kSystemOverlayFlashFreq) & 0x01) != 0 &&
		sErrorMessage.empty() && sNoticeMessage.empty() )
	{
		COLORREF aFrameColor = RGB(0, 180, 0);
		HPEN hFramePen = CreatePen(PS_INSIDEFRAME, 4, aFrameColor);

		HPEN hOldPen = (HPEN)SelectObject(dd.hdc, hFramePen);
		Rectangle(dd.hdc, ps.rects[0].left, ps.rects[0].top,
			ps.rects[0].right, ps.rects[0].bottom);
		SelectObject(dd.hdc, hOldPen);

		DeleteObject(hFramePen);

		// This effectively also erased the dest region
		dd.firstDraw = true;
	}

	if( sSystemOverlayPaintFunc )
	{
		COLORREF oldColor = SetDCBrushColor(dd.hdc, transColor(dd.overlayID));
		sSystemOverlayPaintFunc(dd.hdc, ps.rects[0], dd.firstDraw);
		SetDCBrushColor(dd.hdc, oldColor);
	}

	RECT aTextRect = ps.rects[1];
	InflateRect(&aTextRect, -8, -8);

	if( !sErrorMessage.empty() )
	{
		SetBkColor(dd.hdc, RGB(255, 0, 0));
		SetTextColor(dd.hdc, RGB(255, 255, 0));
		DrawText(dd.hdc, sErrorMessage.c_str(), -1, &aTextRect,
			DT_WORDBREAK | DT_NOPREFIX);
	}

	if( !sNoticeMessage.empty() )
	{
		SetBkColor(dd.hdc, RGB(0, 0, 255));
		SetTextColor(dd.hdc, RGB(255, 255, 255));
		DrawText(dd.hdc, sNoticeMessage.c_str(), -1, &aTextRect,
			DT_RIGHT | DT_BOTTOM | DT_SINGLELINE | DT_NOPREFIX);
	}
}


static const int getCopyRectRequestIconID(
	int theOverlayID, int theMenuID,
	const CopyRectRequest& theRequest)
{
	if( theRequest.overlayID != theOverlayID )
		return 0;
	const OverlayPaintState& ps = sOverlayPaintStates[theOverlayID];
	if( theRequest.menuID != theMenuID )
		return 0;
	if( size_t(theRequest.rectIdx) >= ps.rectDrawCount.size() )
		return 0;
	if( theRequest.drawCount != ps.rectDrawCount[theRequest.rectIdx] )
		return 0;
	const std::vector<LabelDrawCacheEntry>& aLabelCache =
		sMenuDrawCache[theMenuID].labelCache;
	if( size_t(theRequest.labelCacheIdx) >= aLabelCache.size() )
		return 0;
	const LabelDrawCacheEntry* aCacheEntry = 
		&aLabelCache[theRequest.labelCacheIdx];
	if( aCacheEntry->type == eMenuItemLabelType_MultiIcon )
	{
		DBG_ASSERT(size_t(theRequest.multiIconIdx) <
			aCacheEntry->subLabels.size());
		aCacheEntry = &aCacheEntry->subLabels[theRequest.multiIconIdx];
	}
	if( aCacheEntry->type != eMenuItemLabelType_CopyRect )
		return 0;
	return aCacheEntry->copyIconID;
}


static void updateHotspotsMenuLayout(
	int theMenuID,
	OverlayPaintState& ps,
	const MenuLayout& theLayout,
	int theMenuItemCount,
	const SIZE& theTargetSize,
	const RECT& theTargetClipRect,
	POINT& theWinPos,
	SIZE& theWinSize)
{
	DBG_ASSERT(theLayout.style == eMenuStyle_Hotspots);
	ps.rects.reserve(theMenuItemCount + 1);
	ps.rects.resize(1);
	RECT aWinRect = { 0 };
	aWinRect.left = theTargetSize.cx;
	aWinRect.top = theTargetSize.cy;
	for(int i = 0; i < theMenuItemCount; ++i)
	{
		const int aHotspotID = InputMap::menuItemHotspotID(theMenuID, i);
		if( !HotspotMap::isValidHotspotID(aHotspotID) )
		{
			const RECT anEmptyRect = { 0, 0, 0, 0 };
			ps.rects.push_back(anEmptyRect);
			continue;
		}
		const Hotspot& aHotspot = HotspotMap::getHotspot(aHotspotID);
		const POINT& anItemPos = hotspotToPoint(aHotspot, theTargetSize);
		SIZE anItemSize = { theLayout.sizeX, theLayout.sizeY };
		if( aHotspot.w > 0 && aHotspot.h > 0 )
		{
			const double aHotspotScale = HotspotMap::hotspotScale(aHotspotID);
			anItemSize.cx = LONG(aHotspot.w * aHotspotScale * gUIScale + 0.5);
			anItemSize.cy = LONG(aHotspot.h * aHotspotScale * gUIScale + 0.5);
		}
		RECT anItemRect;
		anItemRect.left = anItemPos.x - anItemSize.cx / 2;
		anItemRect.right = anItemRect.left + anItemSize.cx;
		anItemRect.top = anItemPos.y - anItemSize.cy / 2;
		anItemRect.bottom = anItemRect.top + anItemSize.cy;
		ps.rects.push_back(anItemRect);
		aWinRect.left = min(aWinRect.left, anItemRect.left);
		aWinRect.top = min(aWinRect.top, anItemRect.top);
		aWinRect.right = max(aWinRect.right, anItemRect.right);
		aWinRect.bottom = max(aWinRect.bottom, anItemRect.bottom);
	}
	if( theLayout.titleHeight > 0 )
		aWinRect.top -= LONG(ceil(theLayout.titleHeight * gUIScale));
	ps.rects[0] = aWinRect;

	// Clip actual window to target area
	aWinRect.left = max(aWinRect.left, theTargetClipRect.left);
	aWinRect.top = max(aWinRect.top, theTargetClipRect.top);
	aWinRect.right = min(aWinRect.right, theTargetClipRect.right);
	aWinRect.bottom = min(aWinRect.bottom, theTargetClipRect.bottom);
	theWinPos.x = aWinRect.left;
	theWinPos.y = aWinRect.top;
	theWinSize.cx = aWinRect.right - aWinRect.left;
	theWinSize.cy = aWinRect.bottom - aWinRect.top;

	// Make all rects be window-relative instead of target-relative
	for(std::vector<RECT>::iterator itr = ps.rects.begin();
		itr != ps.rects.end(); ++itr)
	{
		itr->left -= theWinPos.x;
		itr->top -= theWinPos.y;
		itr->right -= theWinPos.x;
		itr->bottom -= theWinPos.y;
	}
}


static void markMenuCacheDirtyFor(int theMenuID, const std::string& thePropName)
{
	enum EPropChangeImpact
	{
		ePropChangeImpact_Labels,
		ePropChangeImpact_Position,
		ePropChangeImpact_Layout,
		ePropChangeImpact_BaseApp,
		ePropChangeImpact_ItemApp,
		ePropChangeImpact_Alpha,
		ePropChangeImpact_Reshape,
		ePropChangeImpact_None,
	};

	struct NameToEnumMapper
	{
		typedef StringToValueMap<EPropChangeImpact, u8> NameToEnumMap;
		NameToEnumMap map;
		NameToEnumMapper()
		{
			struct { const char* str; EPropChangeImpact val; }
			kEntries[] = {
				{ "L",							ePropChangeImpact_Labels	},
				{ "R",							ePropChangeImpact_Labels	},
				{ "U",							ePropChangeImpact_Labels	},
				{ "D",							ePropChangeImpact_Labels	},
				{ "Label",						ePropChangeImpact_Labels	},
				{ "Title",						ePropChangeImpact_Labels	},
				{ "Name",						ePropChangeImpact_Labels	},
				{ "String",						ePropChangeImpact_Labels	},
				{ kPositionPropName,			ePropChangeImpact_Position	},
				{ kSyncPositionPropName,		ePropChangeImpact_Position	},
				{ kDrawPriorityPropName,		ePropChangeImpact_Position	},
				{ "Keybinds",					ePropChangeImpact_Position	},
				{ "KeyBindCycle",				ePropChangeImpact_Position	},
				{ "KeybindCycles",				ePropChangeImpact_Position	},
				{ "KBCycle",					ePropChangeImpact_Position	},
				{ "Cycle",						ePropChangeImpact_Position	},
				{ "Array",						ePropChangeImpact_Position	},
				{ "Style",						ePropChangeImpact_Layout	},
				{ "Type",						ePropChangeImpact_Layout	},
				{ kTitleHeightPropName,			ePropChangeImpact_Layout	},
				{ kSyncTitleHeightPropName,		ePropChangeImpact_Layout	},
				{ kItemSizePropName,			ePropChangeImpact_Layout	},
				{ kSyncItemSizePropName,		ePropChangeImpact_Layout	},
				{ kGapSizePropName,				ePropChangeImpact_Layout	},
				{ kSyncGapSizePropName,			ePropChangeImpact_Layout	},
				{ kAlignmentPropName,			ePropChangeImpact_Layout	},
				{ kSyncAlignmentPropName,		ePropChangeImpact_Layout	},
				{ kAltLabelWidthPropName,		ePropChangeImpact_Layout	},
				{ kSyncAltLabelWidthPropName,	ePropChangeImpact_Layout	},
				{ kItemTypePropName,			ePropChangeImpact_BaseApp	},
				{ kFontNamePropName,			ePropChangeImpact_BaseApp	},
				{ kFontSizePropName,			ePropChangeImpact_BaseApp	},
				{ kSyncFontSizePropName,		ePropChangeImpact_BaseApp	},
				{ kFontWeightPropName,			ePropChangeImpact_BaseApp	},
				{ kTitleColorPropName,			ePropChangeImpact_BaseApp	},
				{ kTransColorPropName,			ePropChangeImpact_BaseApp	},
				{ kRadiusPropName,				ePropChangeImpact_BaseApp	},
				{ kFlashTimePropName,			ePropChangeImpact_BaseApp	},
				{ kBorderSizePropName[0],		ePropChangeImpact_ItemApp	},
				{ kBorderColorPropName[0],		ePropChangeImpact_ItemApp	},
				{ kFontColorPropName[0],		ePropChangeImpact_ItemApp	},
				{ kItemColorPropName[0],		ePropChangeImpact_ItemApp	},
				{ kBitmapPropName[0],			ePropChangeImpact_ItemApp	},
				{ kBorderSizePropName[1],		ePropChangeImpact_ItemApp	},
				{ kBorderColorPropName[1],		ePropChangeImpact_ItemApp	},
				{ kFontColorPropName[1],		ePropChangeImpact_ItemApp	},
				{ kItemColorPropName[1],		ePropChangeImpact_ItemApp	},
				{ kBitmapPropName[1],			ePropChangeImpact_ItemApp	},
				{ kBorderSizePropName[2],		ePropChangeImpact_ItemApp	},
				{ kBorderColorPropName[2],		ePropChangeImpact_ItemApp	},
				{ kFontColorPropName[2],		ePropChangeImpact_ItemApp	},
				{ kItemColorPropName[2],		ePropChangeImpact_ItemApp	},
				{ kBitmapPropName[2],			ePropChangeImpact_ItemApp	},
				{ kBorderSizePropName[3],		ePropChangeImpact_ItemApp	},
				{ kBorderColorPropName[3],		ePropChangeImpact_ItemApp	},
				{ kFontColorPropName[3],		ePropChangeImpact_ItemApp	},
				{ kItemColorPropName[3],		ePropChangeImpact_ItemApp	},
				{ kBitmapPropName[3],			ePropChangeImpact_ItemApp	},
				{ kMaxAlphaPropName,			ePropChangeImpact_Alpha		},
				{ kFadeInDelayPropName,			ePropChangeImpact_Alpha		},
				{ kFadeInTimePropName,			ePropChangeImpact_Alpha		},
				{ kFadeOutDelayPropName,		ePropChangeImpact_Alpha		},
				{ kFadeOutTimePropName,			ePropChangeImpact_Alpha		},
				{ kInactiveDelayPropName,		ePropChangeImpact_Alpha		},
				{ kInactiveAlphaPropName,		ePropChangeImpact_Alpha		},
				{ "GridWidth",					ePropChangeImpact_Reshape	},
				{ "ColumnHeight",				ePropChangeImpact_Reshape	},
				{ "ColumnsHeight",				ePropChangeImpact_Reshape	},
				{ "Default",					ePropChangeImpact_None		},
				{ "Init",						ePropChangeImpact_None		},
				{ "Initial",					ePropChangeImpact_None		},
				{ "First",						ePropChangeImpact_None		},
				{ "Start",						ePropChangeImpact_None		},
				{ "Mouse",						ePropChangeImpact_None		},
				{ "Cursor",						ePropChangeImpact_None		},
				{ "Auto",						ePropChangeImpact_None		},
				{ "Back",						ePropChangeImpact_None		},
			};
			map.reserve(ARRAYSIZE(kEntries));
			for(int i = 0; i < ARRAYSIZE(kEntries); ++i)
				map.setValue(kEntries[i].str, kEntries[i].val);
		}
	};
	static NameToEnumMapper sNameToEnumMapper;

	// If name not recognized, assume its a menu item (and hence its label)
	EPropChangeImpact anImpact =
		sNameToEnumMapper.map.valElse(thePropName, ePropChangeImpact_Labels);
	MenuCacheEntry& aMenuCache = sMenuDrawCache[theMenuID];
	const int anOverlayID = InputMap::menuOverlayID(theMenuID);
	const bool menuIsActive =
		Menus::activeMenuForOverlayID(anOverlayID) == theMenuID;

	switch(anImpact)
	{
	case ePropChangeImpact_Labels:
		aMenuCache.labelCache.clear();
		if( menuIsActive)
			gFullRedrawOverlays.set(anOverlayID);
		break;
	case ePropChangeImpact_Position:
		aMenuCache.positionID = kInvalidID;
		if( menuIsActive)
			gReshapeOverlays.set(anOverlayID);
		break;
	case ePropChangeImpact_Layout:
		aMenuCache.labelCache.clear();
		aMenuCache.layoutID = kInvalidID;
		if( menuIsActive)
		{
			gReshapeOverlays.set(anOverlayID);
			gFullRedrawOverlays.set(anOverlayID);
		}
		break;
	case ePropChangeImpact_BaseApp:
		aMenuCache.labelCache.clear();
		aMenuCache.maxBorderSize = -1;
		aMenuCache.appearanceID = kInvalidID;
		if( menuIsActive)
			gFullRedrawOverlays.set(anOverlayID);
		break;
	case ePropChangeImpact_ItemApp:
		aMenuCache.labelCache.clear();
		aMenuCache.maxBorderSize = -1;
		for(int i = 0; i < eMenuItemDrawState_Num; ++i)
			aMenuCache.itemAppearanceID[i] = kInvalidID;
		if( menuIsActive)
			gFullRedrawOverlays.set(anOverlayID);
		break;
	case ePropChangeImpact_Alpha:
		aMenuCache.alphaInfoID = kInvalidID;
		break;
	case ePropChangeImpact_Reshape:
		if( menuIsActive)
			gReshapeOverlays.set(anOverlayID);
		break;
	case ePropChangeImpact_None:
	default:
		// Don't care about this property - ignore it
		break;
	}
}


static void resetCopiedIconSizes()
{
	for(int i = 0, end = intSize(sCopiedIcons.size()); i < end; ++i)
		sCopiedIcons[i].initialized = false;
	for(int i = 0, end = intSize(sMenuDrawCache.size()); i < end; ++i)
	{
		const int anOverlayID = InputMap::menuOverlayID(i);
		const bool menuIsActive =
			Menus::activeMenuForOverlayID(anOverlayID) == i;
		std::vector<LabelDrawCacheEntry>& aLabelCache =
			sMenuDrawCache[i].labelCache;
		for(int j = 0, end = intSize(aLabelCache.size()); j < end; ++j)
		{
			if( aLabelCache[j].type == eMenuItemLabelType_CopyRect ||
				aLabelCache[j].type == eMenuItemLabelType_MultiIcon )
			{
				aLabelCache[j] = LabelDrawCacheEntry();
				if( menuIsActive )
					gFullRedrawOverlays.set(anOverlayID);
			}
		}
	}
	sCopiedIconResetNeeded = false;
}


static void loadAllProfileData()
{
	sCopyIconUpdateRate =
		Profile::getInt("System", "CopyIconFrameTime", sCopyIconUpdateRate);
	sCopyIconsPerFrame =
		Profile::getInt("System", "CopyIconMaxPerFrame", sCopyIconsPerFrame);

	sMenuDrawCache.resize(InputMap::menuCount());
	sOverlayPaintStates.reserve(InputMap::menuOverlayCount());
	sOverlayPaintStates.resize(InputMap::menuOverlayCount());

	// Add base/sentinel 0th entry to some vectors
	sFonts.resize(1);
	sBitmapIcons.resize(1);
	sCopiedIcons.resize(1);
	sMenuPositions.resize(1);
	sMenuLayouts.resize(1);
	sMenuAppearances.resize(1);
	sMenuAlphaInfo.resize(1);
	sMenuItemAppearances.resize(eMenuItemDrawState_Num);

	{// Get bitmaps Profile Section info
		sBitmapsProfileSectionID = Profile::getSectionID(kBitmapsSectionName);
		sBitmapFiles.resize(
			Profile::getSectionProperties(sBitmapsProfileSectionID)->size());
	}

	{// Set up converting text labels to icons
		Profile::PropertyMapPtr aPropMap =
			Profile::getSectionProperties(kIconsSectionName);
		for(int i = 0; i < aPropMap->size(); ++i)
		{
			setLabelIcon(
				aPropMap->keys()[i],
				aPropMap->vals()[i].str);
		}
	}

	// Add data from base [Appearance] section for default look
	sParseSectName = kMenuDefaultSectionName;
	Profile::PropertyMapPtr aDefaultProps =
		Profile::getSectionProperties(kMenuDefaultSectionName);
	fetchMenuLayoutProperties(aDefaultProps, sMenuLayouts[0]);
	fetchBaseAppearanceProperties(aDefaultProps, sMenuAppearances[0]);
	for(int i = 0; i < eMenuItemDrawState_Num; ++i)
	{
		fetchItemAppearanceProperties(aDefaultProps,
			sMenuItemAppearances[i], EMenuItemDrawState(i));
	}
	sMenuAlphaInfo[0] = WindowAlphaInfo();
	fetchAlphaFadeProperties(aDefaultProps, sMenuAlphaInfo[0]);

	{// Add data for the built-in _System menu
		DBG_ASSERT(InputMap::menuStyle(kSystemMenuID) == eMenuStyle_System);
		DBG_ASSERT(InputMap::menuOverlayID(kSystemMenuID) == kSystemOverlayID);
		MenuCacheEntry& theSystemMenu = sMenuDrawCache[kSystemMenuID];
		theSystemMenu.alphaInfoID = 0;
		theSystemMenu.appearanceID = 0;
		for(u16 i = 0; i < eMenuItemDrawState_Num; ++i)
			theSystemMenu.itemAppearanceID[i] = i;
		theSystemMenu.layoutID = 0;
		MenuLayout aMenuLayout;
		aMenuLayout.style = eMenuStyle_System;
		theSystemMenu.layoutID =
			dropTo<u16>(getOrCreateMenuLayoutID(aMenuLayout));
		MenuPosition aMenuPos;
		// Set draw priority to higher than any can be manually set to
		aMenuPos.drawPriority = 127;
		theSystemMenu.positionID =
			dropTo<u16>(getOrCreateMenuPositionID(aMenuPos));
	}

	{// Add data for the built-in _HotspotGuide menu
		DBG_ASSERT(InputMap::menuStyle(kHotspotGuideMenuID) ==
			eMenuStyle_HotspotGuide);
		DBG_ASSERT(InputMap::menuOverlayID(kHotspotGuideMenuID) ==
			kHotspotGuideOverlayID);
		MenuCacheEntry& theHSGuideMenu = sMenuDrawCache[kHotspotGuideMenuID];
		WindowAlphaInfo anAlphaInfo = sMenuAlphaInfo[0];
		anAlphaInfo.maxAlpha = u8(clamp(Profile::getInt(
			aDefaultProps, "HotspotGuideAlpha", 0), 0, 255));
		anAlphaInfo.inactiveFadeOutDelay = u16(clamp(Profile::getInt(
			aDefaultProps, "HotspotGuideDisplayTime", 1000), 0, 0xFFFF));
		anAlphaInfo.inactiveAlpha = 0;
		theHSGuideMenu.alphaInfoID =
			dropTo<u16>(getOrCreateAlphaInfoID(anAlphaInfo));
		MenuAppearance anAppearance = sMenuAppearances[0];
		anAppearance.baseRadius = dropTo<u8>(clamp((Profile::getInt(
			aDefaultProps, "HotspotGuideSize", 6) / 2), 1, 255));
		theHSGuideMenu.appearanceID =
			dropTo<u16>(getOrCreateBaseAppearanceID(anAppearance));
		MenuItemAppearance anItemAppearance =
			sMenuItemAppearances[eMenuItemDrawState_Normal];
		anItemAppearance.baseColor = RGB(128, 128, 128);
		if( PropString p = getPropString(aDefaultProps, "HotspotGuideRGB") )
			anItemAppearance.baseColor = stringToRGB(p.str);
		theHSGuideMenu.itemAppearanceID[eMenuItemDrawState_Normal] =
			dropTo<u16>(getOrCreateItemAppearanceID(anItemAppearance));
		MenuLayout aMenuLayout;
		aMenuLayout.style = eMenuStyle_HotspotGuide;
		theHSGuideMenu.layoutID =
			dropTo<u16>(getOrCreateMenuLayoutID(aMenuLayout));
		MenuPosition aMenuPos;
		// Lower than any can be manually set to
		aMenuPos.drawPriority = -127;
		theHSGuideMenu.positionID =
			dropTo<u16>(getOrCreateMenuPositionID(aMenuPos));
	}

	// Load data for remaining menus
	// Strictly speaking this isn't necessary, as they would be loaded when
	// render the menu later anyway, but this forces any error messages for
	// incorrect data in the profile to be reported immediately
	for(int aMenuID = 0, end = InputMap::menuCount(); aMenuID < end; ++aMenuID)
	{
		if( aMenuID == kHotspotGuideMenuID || aMenuID == kSystemMenuID )
			continue;
		getMenuPosition(aMenuID);
		getMenuLayout(aMenuID);
		getMenuAppearance(aMenuID);
		getMenuAlphaInfo(aMenuID);
		for(EMenuItemDrawState aDrawState = EMenuItemDrawState(0);
			aDrawState < eMenuItemDrawState_Num;
			aDrawState = EMenuItemDrawState(aDrawState + 1))
		{
			getMenuItemAppearance(aMenuID, aDrawState);
		}
	}

	sCacheIncreaseCount = 0;
}


//------------------------------------------------------------------------------
// Global Functions
//------------------------------------------------------------------------------

void init()
{
	DBG_ASSERT(sOverlayPaintStates.empty());
	sSystemOverlayPaintFunc = NULL;
	loadAllProfileData();

	// Set data for remaining menus
	// Strictly speaking this isn't necessary, as they would be loaded when
	// render the menu later anyway, but this forces any error messages for
	// incorrect data in the profile to be reported immediately
	for(int aMenuID = 0, end = InputMap::menuCount(); aMenuID < end; ++aMenuID)
	{
		if( aMenuID == kHotspotGuideMenuID || aMenuID == kSystemMenuID )
			continue;
		getMenuPosition(aMenuID);
		getMenuLayout(aMenuID);
		getMenuAppearance(aMenuID);
		getMenuAlphaInfo(aMenuID);
		for(EMenuItemDrawState aDrawState = EMenuItemDrawState(0);
			aDrawState < eMenuItemDrawState_Num;
			aDrawState = EMenuItemDrawState(aDrawState + 1))
		{
			getMenuItemAppearance(aMenuID, aDrawState);
		}
	}
	sParseSectName.clear();
	sParsePropName.clear();
	for(int i = 0, end = intSize(sBitmapFiles.size()); i < end; ++i)
	{
		DeleteObject(sBitmapFiles[i].handle);
		sBitmapFiles[i].handle = NULL;
	}
	sNewProfileDataFetched = false;

	// Make sure paint states rects get initialized via updateWindowLayout
	gReshapeOverlays.set();
}


void loadProfileChanges()
{
	// Certain sections are rarely changed yet would have a large ripple effect,
	// so a full reload is easiest for them.
	// Also, to clean up wasted memory and GDI objects from orphaned items in
	// the draw cache (fonts, pens, menu draw cache sub-structs, etc) due to
	// minor changes, an occassional full reload is used to flush the cache.
	const Profile::SectionsMap& theProfileMap = Profile::changedSections();
	if( sCacheIncreaseCount >= kCacheIncreaseCountForFullReload ||
		size_t(InputMap::menuCount()) > sMenuDrawCache.size() ||
		theProfileMap.contains(kBitmapsSectionName) ||
		theProfileMap.contains(kMenuDefaultSectionName) ||
		theProfileMap.contains(kIconsSectionName) )
	{
		cleanup();
		loadAllProfileData();
		gFullRedrawOverlays.set();
		gReshapeOverlays.set();
		return;
	}

	if( theProfileMap.contains("System") )
	{
		sCopyIconUpdateRate =
			Profile::getInt("System", "CopyIconFrameTime", sCopyIconUpdateRate);
	}

	// Check for changes to any hotspots
	const BitVector<512>& aChangedHotspotSet = HotspotMap::changedHotspots();
	if( aChangedHotspotSet.any() )
	{
		gRefreshOverlays.set(kHotspotGuideOverlayID);
		// Set any copy icons using a changed hotspot to update their data
		for(int i = 0, end = intSize(sCopiedIcons.size()); i < end; ++i)
		{
			if( aChangedHotspotSet.test(sCopiedIcons[i].hotspotID) )
				sCopiedIcons[i].initialized = false;
		}
		// Trigger a reshape for any active menus that use changed hotspots
		for(int i = 0, end = InputMap::menuOverlayCount(); i < end; ++i)
		{
			const int aMenuID = Menus::activeMenuForOverlayID(i);
			if( InputMap::menuHotspotsChanged(aMenuID) )
				gReshapeOverlays.set(i);
		}
	}

	// Check for changes to any menus
	for(int aMenuID = 0, end = InputMap::menuCount(); aMenuID < end; ++aMenuID)
	{
		if( aMenuID == kSystemMenuID || aMenuID == kHotspotGuideMenuID )
			continue;

		if( Profile::PropertyMapPtr aPropMap = theProfileMap.find(
				InputMap::menuSectionName(aMenuID)) )
		{
			for(int aPropIdx = 0; aPropIdx < aPropMap->size(); ++aPropIdx)
				markMenuCacheDirtyFor(aMenuID, aPropMap->keys()[aPropIdx]);
		}

		const int aRootMenuID = InputMap::rootMenuOfMenu(aMenuID);
		if( aRootMenuID == aMenuID )
			continue;

		// Also mark sub-menus dirty for any changes to their root menu,
		// since sub-menus can inherit properties from the root menu
		if( Profile::PropertyMapPtr aPropMap = theProfileMap.find(
				InputMap::menuSectionName(aRootMenuID)) )
		{
			for(int aPropIdx = 0; aPropIdx < aPropMap->size(); ++aPropIdx)
				markMenuCacheDirtyFor(aMenuID, aPropMap->keys()[aPropIdx]);
		}
	}
}


void cleanup()
{
	for(int i = 0, end = intSize(sAutoSizedFonts.size()); i < end; ++i)
		DeleteObject(sAutoSizedFonts[i].handle);
	for(int i = 0, end = intSize(sFonts.size()); i < end; ++i)
		DeleteObject(sFonts[i].handle);
	for(int i = 0, end = intSize(sPens.size()); i < end; ++i)
		DeleteObject(sPens[i].handle);
	for(int i = 0, end = intSize(sBitmapFiles.size()); i < end; ++i)
		DeleteObject(sBitmapFiles[i].handle);
	for(int i = 0, end = intSize(sCopiedIcons.size()); i < end; ++i)
		DeleteObject(sCopiedIcons[i].image);
	for(int i = 0, end = intSize(sBitmapIcons.size()); i < end; ++i)
	{
		DeleteObject(sBitmapIcons[i].image);
		DeleteObject(sBitmapIcons[i].mask);
	}

	sFonts.clear();
	sPens.clear();
	sBitmapFiles.clear();
	sBitmapIcons.clear();
	sLabelIcons.clear();
	sMenuPositions.clear();
	sMenuLayouts.clear();
	sMenuAppearances.clear();
	sMenuItemAppearances.clear();
	sMenuAlphaInfo.clear();
	sOverlayPaintStates.clear();
	sMenuDrawCache.clear();
	sAutoSizedFonts.clear();
	sCopiedIcons.clear();
	sAutoRefreshCopyRectQueue.clear();
	sErrorMessage.clear();
	sErrorMessageTimer = 0;
	sParseSectName.clear();
	sParsePropName.clear();

	DeleteDC(sBitmapDrawSrc);
	sBitmapDrawSrc = NULL;
	DeleteObject(sClipRegion);
	sClipRegion = NULL;
	sCacheIncreaseCount = 0;

	if( gShutdown )
		sSystemOverlayPaintFunc = NULL;
}


void update()
{
	// Handle display of error messages and other notices via _System menu
	if( sErrorMessageTimer > 0 )
	{
		sErrorMessageTimer -= gAppFrameTime;
		if( sErrorMessageTimer <= 0 )
		{
			sErrorMessageTimer = 0;
			sErrorMessage.clear();
			gFullRedrawOverlays.set(kSystemOverlayID);
		}
	}
	else if( !gErrorString.empty() && !hadFatalError() )
	{
		sErrorMessage =
			widen("MMOGO ERROR: ") +
			gErrorString +
			widen("\nCheck MMOGO.log for other possible errors!");
		sErrorMessageTimer = max<int>(
			kNoticeStringMinTime,
			int(kNoticeStringDisplayTimePerChar *
				sErrorMessage.size()));
		gErrorString.clear();
		gFullRedrawOverlays.set(kSystemOverlayID);
	}

	if( sNoticeMessageTimer > 0 )
	{
		sNoticeMessageTimer -= gAppFrameTime;
		if( sNoticeMessageTimer <= 0 )
		{
			sNoticeMessageTimer = 0;
			sNoticeMessage.clear();
			gFullRedrawOverlays.set(kSystemOverlayID);
		}
	}
	if( !gNoticeString.empty() )
	{
		sNoticeMessage = gNoticeString;
		sNoticeMessageTimer = max<int>(
			kNoticeStringMinTime,
			int(kNoticeStringDisplayTimePerChar *
				sNoticeMessage.size()));
		gNoticeString.clear();
		gFullRedrawOverlays.set(kSystemOverlayID);
	}

	bool showSystemBorder = false;
	if( sSystemBorderFlashTimer > 0 )
	{
		showSystemBorder =
			sErrorMessage.empty() && sNoticeMessage.empty() &&
			((sSystemBorderFlashTimer / kSystemOverlayFlashFreq) & 0x01) != 0;
		sSystemBorderFlashTimer =
			max(0, sSystemBorderFlashTimer - gAppFrameTime);
		if( gVisibleOverlays.test(kSystemOverlayID) != showSystemBorder )
			gRefreshOverlays.set(kSystemOverlayID);
	}

	#ifdef DEBUG_DRAW_TOTAL_OVERLAY_FRAME
		showSystemBorder = true;
	#endif

	gVisibleOverlays.set(kSystemOverlayID,
		!sNoticeMessage.empty() ||
		!sErrorMessage.empty() ||
		sSystemOverlayPaintFunc ||
		showSystemBorder);

	if( gVisibleOverlays.test(kSystemOverlayID) )
		gActiveOverlays.set(kSystemOverlayID);

	// Check for updates to other menus
	for(int i = 0, end = InputMap::menuOverlayCount(); i < end; ++i)
	{
		const int aMenuID = Menus::activeMenuForOverlayID(i);
		switch(InputMap::menuStyle(aMenuID))
		{
		case eMenuStyle_KBCycleLast:
			if( gKeyBindCycleLastIndexChanged.test(
					InputMap::menuKeyBindCycleID(aMenuID)) )
			{
				gActiveOverlays.set(i);
				gReshapeOverlays.set(i);
			}
			break;
		case eMenuStyle_KBCycleDefault:
			if( gKeyBindCycleDefaultIndexChanged.test(
					InputMap::menuKeyBindCycleID(aMenuID)) )
			{
				gActiveOverlays.set(i);
				gReshapeOverlays.set(i);
			}
			break;
		case eMenuStyle_Highlight:
			if( gRefreshOverlays.test(i) ||
				gFullRedrawOverlays.test(i) )
			{
				// This menu style needs to reshape (move) instead of
				// re-drawing in order to show changes to selected item
				gReshapeOverlays.set(i);
				gRefreshOverlays.reset(i);
			}
			break;
		}

		// Update flash effect on confirmed menu item
		OverlayPaintState& aPaintState = sOverlayPaintStates[i];
		const MenuAppearance& aMenuApp = getMenuAppearance(aMenuID);
		if( gConfirmedMenuItem[i] != kInvalidID )
		{
			if( aMenuApp.flashMaxTime )
			{
				aPaintState.flashing = gConfirmedMenuItem[i];
				aPaintState.flashStartTime = gAppRunTime;
				gRefreshOverlays.set(i);
			}
			gConfirmedMenuItem[i] = kInvalidID;
		}
		else if( aPaintState.flashing != kInvalidID &&
				 (gAppRunTime - aPaintState.flashStartTime)
					> aMenuApp.flashMaxTime )
		{
			aPaintState.flashing = kInvalidID;
			gRefreshOverlays.set(i);
		}
	}

	switch(gHotspotsGuideMode)
	{
	case eHotspotGuideMode_Disabled:
		gVisibleOverlays.reset(kHotspotGuideOverlayID);
		break;
	case eHotspotGuideMode_Redraw:
		gRefreshOverlays.set(kHotspotGuideOverlayID);
		// fall through
	case eHotspotGuideMode_Redisplay:
		gActiveOverlays.set(kHotspotGuideOverlayID);
		gHotspotsGuideMode = eHotspotGuideMode_Showing;
		// fall through
	case eHotspotGuideMode_Showing:
		gVisibleOverlays.set(kHotspotGuideOverlayID);
		break;
	}

	if( sCopiedIconResetNeeded )
		resetCopiedIconSizes();

	// Update auto-refresh of idle copy-from-target icons
	// This system is set up to only force-redraw one icon per update,
	// but still have each icon individually only redraw at
	// sCopyIconUpdateRate, to spread the copy-paste operations out over
	// multiple frames and hopefully reduce impact on framerate.
	sTargetCopiesAllowedThisFrame = sCopyIconsPerFrame;
	if( sCopyIconPriorityLevel < 2 )
	{
		++sCopyIconPriorityLevel;
		sAutoRefreshCopyRectTime = 0;
	}
	else if( gAppRunTime >= sAutoRefreshCopyRectTime )
	{
		int validItemCount = 0;
		for(std::vector<CopyRectRequest>::iterator itr =
			sAutoRefreshCopyRectQueue.begin(), next_itr = itr;
			itr != sAutoRefreshCopyRectQueue.end(); itr = next_itr)
		{
			++next_itr;
			DBG_ASSERT(size_t(itr->overlayID) < sOverlayPaintStates.size());
			OverlayPaintState& aPaintState =
				sOverlayPaintStates[itr->overlayID];
			const int aMenuID = Menus::activeMenuForOverlayID(itr->overlayID);
			if( !getCopyRectRequestIconID(itr->overlayID, aMenuID, *itr) )
			{// Invalid request now, just remove it from queue
				next_itr = sAutoRefreshCopyRectQueue.erase(itr);
				continue;
			}
			if( validItemCount == 0 && !aPaintState.copyRectQueue.empty() )
			{
				// Should only be adding low-priority copies to empty queues.
				// A non-empty queue at this time indicates the window was not
				// able to refresh the icon, possibly because it is hidden.
				// Mave all entries from the refresh queue back this window's
				// queue as high-priority requests for next time it updates.
				aPaintState.copyRectQueue.front().lowPriority = false;
				aPaintState.copyRectQueue.push_back(*itr);
				aPaintState.copyRectQueue.back().lowPriority = false;
				next_itr = sAutoRefreshCopyRectQueue.erase(itr);
				continue;
			}
			// Only first valid item found actually refreshes, and only once
			// have waited at least one time since found valid items
			if( validItemCount++ == 0 && sAutoRefreshCopyRectTime > 0 )
			{
				aPaintState.copyRectQueue.push_back(*itr);
				aPaintState.copyRectQueue.back().lowPriority = true;
				// Still need to continue to count valid items for refresh
				// timing, but this one no longer need be in the queue
				next_itr = sAutoRefreshCopyRectQueue.erase(itr);
				sTargetCopiesAllowedThisFrame = 1;
			}
		}
		// Evenly space total refresh rate time by number of found items,
		// or if none found then set to 0 to keep checking every update but
		// also prevent instant-refresh of the first item that requests it
		if( validItemCount )
		{
			sAutoRefreshCopyRectTime = gAppRunTime +
				sCopyIconUpdateRate / validItemCount;
		}
		else
		{
			sAutoRefreshCopyRectTime = 0;
		}
	}

	if( HotspotMap::changedHotspots().test(eSpecialHotspot_LastCursorPos) )
	{// Move any overlays tied directly to cursor position
		for(int i = 0, end = InputMap::menuOverlayCount(); i < end; ++i)
		{
			if( InputMap::menuOriginHotspotID(
					Menus::activeMenuForOverlayID(i))
						== eSpecialHotspot_LastCursorPos )
			{
				gReshapeOverlays.set(i);
			}
		}
	}

	gKeyBindCycleLastIndexChanged.reset();
	gKeyBindCycleDefaultIndexChanged.reset();

	if( sNewProfileDataFetched )
	{
		sParseSectName.clear();
		sParsePropName.clear();
		// Bitmap files are aren't needed once icons have been created from them
		for(int i = 0, end = intSize(sBitmapFiles.size()); i < end; ++i)
		{
			DeleteObject(sBitmapFiles[i].handle);
			sBitmapFiles[i].handle = NULL;
		}
		sNewProfileDataFetched = false;
	}
}


void updateScaling()
{
	if( sMenuDrawCache.empty() )
		return;

	// Clear auto-sized fonts and border pens so they'll regenerate at new scale
	for(int i = 0, end = intSize(sAutoSizedFonts.size()); i < end; ++i)
		DeleteObject(sAutoSizedFonts[i].handle);
	sCacheIncreaseCount -= intSize(sAutoSizedFonts.size());
	sAutoSizedFonts.clear();
	for(int i = 0, end = intSize(sPens.size()); i < end; ++i)
		DeleteObject(sPens[i].handle);
	sPens.clear();

	// Clear label cache data for each menu since they are affected by scale
	for(int i = 0, end = intSize(sMenuDrawCache.size()); i < end; ++i)
	{
		sMenuDrawCache[i].labelCache.clear();
		// Also reset max border size
		sMenuDrawCache[i].maxBorderSize = -1;
	}

	// Re-init copy rect icon data since they are also affected by scale
	// (and are only referenced by label cache which was just cleared above)
	for(int i = 0, end = intSize(sCopiedIcons.size()); i < end; ++i)
		sCopiedIcons[i].initialized = false;

	// Update radius scaling for each MenuAppearance
	for(int i = 0, end = intSize(sMenuAppearances.size()); i < end; ++i)
	{
		MenuAppearance& aMenuApp = sMenuAppearances[i];
		if( aMenuApp.baseRadius || aMenuApp.radius )
		{
			aMenuApp.radius = u8(clamp(int(
				aMenuApp.baseRadius * gUIScale), 0, 0xFF));
		}
	}

	// Re-create base font handle for each base menu font (skip dummy 0th font)
	for(int i = 1, end = intSize(sFonts.size()); i < end; ++i)
	{
		DeleteObject(sFonts[i].handle);
		sFonts[i].handle = NULL;
		createBaseFontHandle(sFonts[i]);
	}

	// Update border pen for each MenuItemAppearance
	for(int i = 0, end = intSize(sMenuItemAppearances.size()); i < end; ++i)
	{
		MenuItemAppearance& aMenuItemApp = sMenuItemAppearances[i];
		aMenuItemApp.borderSize = 0;
		if( aMenuItemApp.baseBorderSize > 0 )
		{
			aMenuItemApp.borderSize = u8(clamp(int(
				aMenuItemApp.baseBorderSize * gUIScale), 1, 0xFF));
		}
		aMenuItemApp.borderPen = getBorderPenHandle(
			aMenuItemApp.borderSize,
			aMenuItemApp.borderColor);
	}
}


void refreshCopyIconCache()
{
	// Clear all copy-from-icon label cache data, since it is based on
	// the size and position of the target being copied from
	resetCopiedIconSizes();
}


void paintWindowContents(
	HDC hdc,
	const SIZE& theTargetSize,
	int theOverlayID,
	bool needsInitialErase,
	bool allowCopyFromTarget)
{
	const int theMenuID = Menus::activeMenuForOverlayID(theOverlayID);
	DBG_ASSERT(size_t(theOverlayID) < sOverlayPaintStates.size());
	OverlayPaintState& ps = sOverlayPaintStates[theOverlayID];

	// Bitmap BG's have unpredictable shape so should always fully re-draw
	if( getMenuAppearance(theMenuID).itemType == eMenuItemType_Bitmap )
		needsInitialErase = true;

	DrawData dd;
	dd.hdc = hdc;
	dd.menuID = theMenuID;
	dd.overlayID = theOverlayID;
	dd.targetSize = theTargetSize;
	dd.itemDrawState = eMenuItemDrawState_Normal;
	dd.firstDraw = needsInitialErase;
	dd.useCopyIcons = allowCopyFromTarget;

	const EMenuStyle aMenuStyle = getMenuLayout(theMenuID).style;
	DBG_ASSERT(!ps.rects.empty());
	if( !sBitmapDrawSrc )
		sBitmapDrawSrc = CreateCompatibleDC(dd.hdc);
	if( !sClipRegion )
		sClipRegion = CreateRectRgn(0, 0, 0, 0);

	// Select the transparent color (erase) brush by default first
	SelectObject(dd.hdc, GetStockObject(DC_BRUSH));
	SetDCBrushColor(dd.hdc, getMenuAppearance(theMenuID).transColor);

	#ifdef _DEBUG
		COLORREF aFrameColor = RGB(0, 0, 0);
		#ifdef DEBUG_DRAW_OVERLAY_FRAMES
			aFrameColor = RGB(0, 0, 200);
		#endif
	#ifdef DEBUG_DRAW_TOTAL_OVERLAY_FRAME
		if( aMenuStyle == eMenuStyle_System )
			aFrameColor = RGB(255, 0, 0);
	#endif
	if( aFrameColor != RGB(0, 0, 0) && needsInitialErase )
	{
		HPEN hFramePen = CreatePen(PS_INSIDEFRAME, 3, aFrameColor);

		HPEN hOldPen = (HPEN)SelectObject(dd.hdc, hFramePen);
		Rectangle(hdc,
			ps.rects[0].left, ps.rects[0].top,
			ps.rects[0].right, ps.rects[0].bottom);
		SelectObject(dd.hdc, hOldPen);

		DeleteObject(hFramePen);

		// This effectively also erased the dest region
		needsInitialErase = false;
	}
	#endif // _DEBUG

	if( needsInitialErase )
	{
		eraseRect(dd, ps.rects[0]);
		ps.copyRectQueue.clear();
	}

	switch(aMenuStyle)
	{
	case eMenuStyle_List:
	case eMenuStyle_Bar:
	case eMenuStyle_Grid:
	case eMenuStyle_Columns:		drawBasicMenu(dd);		break;
	case eMenuStyle_Slots:			drawSlotsMenu(dd);		break;
	case eMenuStyle_4Dir:			draw4DirMenu(dd);		break;
	case eMenuStlye_Ring:			/* TODO */				break;
	case eMenuStyle_Radial:			/* TODO */				break;
	case eMenuStyle_Hotspots:		drawBasicMenu(dd);		break;
	case eMenuStyle_Highlight:		drawHighlightMenu(dd);	break;
	case eMenuStyle_HUD:
	case eMenuStyle_KBCycleLast:
	case eMenuStyle_KBCycleDefault:	drawHUDElement(dd);		break;
	case eMenuStyle_HotspotGuide:	drawHSGuide(dd);		break;
	case eMenuStyle_System:			drawSystemOverlay(dd);	break;
	default:						DBG_ASSERT(false && "Invaild Menu Style");
	}

	// Don't copy icons on same frame as painting anything else
	sTargetCopiesAllowedThisFrame = 0;
}


bool copyContentsFromTarget(
	HDC hdc,
	HDC hCaptureDC,
	const POINT& theCaptureOffset,
	const SIZE& theTargetSize,
	int theOverlayID,
	bool& bitmapFinalized)
{
	const int theMenuID = Menus::activeMenuForOverlayID(theOverlayID);
	DBG_ASSERT(size_t(theOverlayID) < sOverlayPaintStates.size());
	OverlayPaintState& ps = sOverlayPaintStates[theOverlayID];

	if( sCopiedIconResetNeeded )
		return ps.copyRectQueue.empty();

	DrawData dd;
	dd.hdc = hdc;
	dd.menuID = theMenuID;
	dd.overlayID = theOverlayID;
	dd.targetSize = theTargetSize;
	dd.itemDrawState = eMenuItemDrawState_Normal;
	dd.firstDraw = false;
	dd.useCopyIcons = true;

	static std::vector<CopyRectRequest> sQuickCopyRetryQueue;
	
	while(sTargetCopiesAllowedThisFrame > 0 && !ps.copyRectQueue.empty())
	{
		const CopyRectRequest& aCopyRequest = ps.copyRectQueue.front();
		if( int aCopyIconID = getCopyRectRequestIconID(
				theOverlayID, theMenuID, aCopyRequest) )
		{
			DBG_ASSERT(size_t(aCopyIconID) < sCopiedIcons.size());
			CopiedBitmapIcon& theIcon = sCopiedIcons[aCopyIconID];

			// Delay low-priority copies until all other requests completed
			if( !aCopyRequest.lowPriority || sCopyIconPriorityLevel >= 2 )
			{
				updateCopiedBitmapIcon(
					dd, hCaptureDC, theCaptureOffset, theIcon);
				if( theIcon.updated )
				{
					drawCopiedBitmapIcon(dd, theIcon, aCopyRequest);
					--sTargetCopiesAllowedThisFrame;
					// Flag a change has been made so bitmap needs re-processing
					bitmapFinalized = false;
					// Don't allow low-priority copies after a high-priority one
					if( !aCopyRequest.lowPriority )
						sCopyIconPriorityLevel = 0;
				}
			}
			// Set to re-copy the icon later
			if( theIcon.updated || !hCaptureDC )
				sAutoRefreshCopyRectQueue.push_back(aCopyRequest);
			else if( theIcon.valid )
				sQuickCopyRetryQueue.push_back(aCopyRequest);
		}

		ps.copyRectQueue.erase(ps.copyRectQueue.begin());
	}

	if( !sQuickCopyRetryQueue.empty() )
	{
		ps.copyRectQueue.insert(ps.copyRectQueue.end(),
			sQuickCopyRetryQueue.begin(), sQuickCopyRetryQueue.end());
		sQuickCopyRetryQueue.clear();
	}

	// Delay fading in overlays until copies are complete
	return ps.copyRectQueue.empty();
}


void updateWindowLayout(
	int theOverlayID,
	const SIZE& theTargetSize,
	const RECT& theTargetClipRect,
	POINT& theWinPos,
	SIZE& theWinSize)
{
	const int theMenuID = Menus::activeMenuForOverlayID(theOverlayID);
	DBG_ASSERT(size_t(theOverlayID) < sOverlayPaintStates.size());
	OverlayPaintState& ps = sOverlayPaintStates[theOverlayID];
	const MenuPosition& thePos = getMenuPosition(theMenuID);
	const MenuLayout& theLayout = getMenuLayout(theMenuID);
	EAlignment theAlignmentX = theLayout.alignmentX;
	EAlignment theAlignmentY = theLayout.alignmentY;

	// To prevent too many rounding errors, initially calculate everything
	// as if gUIScale has value 1.0, then apply gUIScale it in a later step.
	double aWinBasePosX = 0;
	double aWinBasePosY = 0;
	double aWinScalingPosX = 0;
	double aWinScalingPosY = 0;
	double aWinBaseSizeX = 0;
	double aWinBaseSizeY = 0;
	double aWinScalingSizeX = theLayout.sizeX;
	double aWinScalingSizeY = theLayout.sizeY;
	int aMenuItemCount = 0;
	int aMenuItemXCount = 1;
	int aMenuItemYCount = 1;
	switch(theLayout.style)
	{
	case eMenuStyle_Slots:
		aWinScalingSizeX += theLayout.altLabelWidth;
		aMenuItemYCount = aMenuItemCount =
			theLayout.maxDisplayCount > 0
				? min<int>(theLayout.maxDisplayCount,
						InputMap::menuItemCount(theMenuID))
				: InputMap::menuItemCount(theMenuID);
		ps.rects.reserve(1 + aMenuItemCount);
		aWinBaseSizeY *= aMenuItemYCount;
		aWinScalingSizeY *= aMenuItemYCount;
		if( aMenuItemYCount > 1 )
			aWinScalingSizeY += theLayout.gapSizeY * (aMenuItemYCount - 1);
		aWinScalingSizeY += theLayout.titleHeight;
		break;
	case eMenuStyle_List:
		aMenuItemYCount = aMenuItemCount = InputMap::menuItemCount(theMenuID);
		ps.rects.reserve(1 + aMenuItemCount);
		aWinBaseSizeY *= aMenuItemYCount;
		aWinScalingSizeY *= aMenuItemYCount;
		if( aMenuItemYCount > 1 )
			aWinScalingSizeY += theLayout.gapSizeY * (aMenuItemYCount - 1);
		aWinScalingSizeY += theLayout.titleHeight;
		break;
	case eMenuStyle_Bar:
		aMenuItemXCount = aMenuItemCount = InputMap::menuItemCount(theMenuID);
		ps.rects.reserve(1 + aMenuItemCount);
		aWinScalingSizeX *= aMenuItemXCount;
		if( aMenuItemXCount > 1 )
			aWinScalingSizeX += theLayout.gapSizeX * (aMenuItemXCount - 1);
		aWinScalingSizeY += theLayout.titleHeight;
		break;
	case eMenuStyle_Grid:
	case eMenuStyle_Columns:
		aMenuItemCount = InputMap::menuItemCount(theMenuID);
		aMenuItemXCount = InputMap::menuGridWidth(theMenuID);
		aMenuItemYCount = InputMap::menuGridHeight(theMenuID);
		ps.rects.reserve(1 + aMenuItemCount);
		aWinBaseSizeY *= aMenuItemYCount;
		aWinScalingSizeX *= aMenuItemXCount;
		aWinScalingSizeY *= aMenuItemYCount;
		if( aMenuItemXCount > 1 )
			aWinScalingSizeX += theLayout.gapSizeX * (aMenuItemXCount-1);
		if( aMenuItemYCount > 1 )
			aWinScalingSizeY += theLayout.gapSizeY * (aMenuItemYCount-1);
		aWinScalingSizeY += theLayout.titleHeight;
		break;
	case eMenuStyle_4Dir:
		ps.rects.reserve(1 + 4);
		aWinScalingSizeX = aWinScalingSizeX * 2 + theLayout.gapSizeX;
		aWinScalingSizeY = aWinScalingSizeY * 3 + theLayout.gapSizeY * 2;
		aWinScalingSizeY += theLayout.titleHeight;
		break;
	case eMenuStyle_Hotspots:
		// Whole different function for this style
		updateHotspotsMenuLayout(
			theMenuID, ps, theLayout, aMenuItemCount,
			theTargetSize, theTargetClipRect,
			theWinPos, theWinSize);
		return;
	case eMenuStyle_HUD:
		ps.rects.reserve(1);
		break;
	case eMenuStyle_Highlight:
	case eMenuStyle_KBCycleLast:
	case eMenuStyle_KBCycleDefault:
		ps.rects.reserve(1);
		theAlignmentX = eAlignment_Center;
		theAlignmentY = eAlignment_Center;
		if( int aHotspotID = theLayout.style == eMenuStyle_Highlight
				? InputMap::menuItemHotspotID(
					theMenuID, Menus::selectedItem(theMenuID))
				: InputMap::KeyBindCycleHotspotID(
					thePos.parentKBCycleID,
					theLayout.style == eMenuStyle_KBCycleLast &&
					gKeyBindCycleLastIndex[thePos.parentKBCycleID] >= 0
						? gKeyBindCycleLastIndex[thePos.parentKBCycleID]
						: gKeyBindCycleDefaultIndex[thePos.parentKBCycleID]) )
		{
			const Hotspot& aHotspot = HotspotMap::getHotspot(aHotspotID);
			aWinBasePosX = LONG(u16ToRangeVal(
				aHotspot.x.anchor, theTargetSize.cx));
			aWinBasePosY = LONG(u16ToRangeVal(
				aHotspot.y.anchor, theTargetSize.cy));
			aWinScalingPosX += aHotspot.x.offset;
			aWinScalingPosY += aHotspot.y.offset;
			if( aHotspot.w != 0 || aHotspot.h != 0 )
			{
				const double aHotspotScale =
					HotspotMap::hotspotScale(aHotspotID);
				aWinScalingSizeX = aHotspot.w * aHotspotScale;
				aWinScalingSizeY = aHotspot.h * aHotspotScale;
			}
		}
		break;
	case eMenuStyle_HotspotGuide:
	case eMenuStyle_System:
		ps.rects.reserve(2);
		aWinBaseSizeX = theTargetSize.cx;
		aWinBaseSizeY = theTargetSize.cy;
		aWinScalingSizeX = 0;
		aWinScalingSizeY = 0;
		break;
	default:
		DBG_ASSERT(false && "Unhandled menu style in updateWindowLayout()!");
		break;
	}

	{// Get base window position (top-left corner) assuming top-left alignment
		const Hotspot::Coord* anOriginX;
		const Hotspot::Coord* anOriginY;
		if( thePos.hotspotOrigin )
		{
			const int aHotspotID = InputMap::menuOriginHotspotID(theMenuID);
			anOriginX = &HotspotMap::getHotspot(aHotspotID).x;
			anOriginY = &HotspotMap::getHotspot(aHotspotID).y;
		}
		else
		{
			anOriginX = &thePos.originX;
			anOriginY = &thePos.originY;
		}

		aWinBasePosX += LONG(u16ToRangeVal(
			anOriginX->anchor, theTargetSize.cx));
		aWinBasePosY += LONG(u16ToRangeVal(
			anOriginY->anchor, theTargetSize.cy));
		aWinScalingPosX += anOriginX->offset;
		aWinScalingPosY += anOriginY->offset;
	}

	// Adjust position according to size and alignment settings
	switch(theAlignmentX)
	{
	case eAlignment_Min:
		// Do nothing
		break;
	case eAlignment_Center:
		aWinBasePosX -= aWinBaseSizeX * 0.5;
		aWinScalingPosX -= aWinScalingSizeX * 0.5;
		break;
	case eAlignment_Max:
		aWinBasePosX += 1;
		aWinBasePosX -= aWinBaseSizeX;
		aWinScalingPosX -= aWinScalingSizeX;
		break;
	}
	switch(theAlignmentY)
	{
	case eAlignment_Min:
		// Do nothing
		break;
	case eAlignment_Center:
		aWinBasePosY -= aWinBaseSizeY * 0.5;
		aWinScalingPosY -= aWinScalingSizeY * 0.5;
		break;
	case eAlignment_Max:
		aWinBasePosY += 1;
		aWinBasePosY -= aWinBaseSizeY;
		aWinScalingPosY -= aWinScalingSizeY;
		break;
	}

	// Apply UI scale to scaling portions of each coordinate
	if( gUIScale != 1.0 )
	{
		aWinScalingSizeX *= gUIScale;
		aWinScalingSizeY *= gUIScale;
		aWinScalingPosX *= gUIScale;
		aWinScalingPosY *= gUIScale;
	}

	// Add together base and scaling portions and round off
	int aWinSizeX = int(max(0.0, ceil(aWinBaseSizeX + aWinScalingSizeX)));
	int aWinSizeY = int(max(0.0, ceil(aWinBaseSizeY + aWinScalingSizeY)));
	int aWinPosX = int(floor(aWinBasePosX + aWinScalingPosX));
	int aWinPosY = int(floor(aWinBasePosY + aWinScalingPosY));

	// Clip actual window to target area
	RECT aWinRect =
		{ aWinPosX, aWinPosY, aWinPosX + aWinSizeX, aWinPosY + aWinSizeY };
	RECT aWinClippedRect;
	aWinClippedRect.left = max(aWinRect.left, theTargetClipRect.left);
	aWinClippedRect.top = max(aWinRect.top, theTargetClipRect.top);
	aWinClippedRect.right = min(aWinRect.right, theTargetClipRect.right);
	aWinClippedRect.bottom = min(aWinRect.bottom, theTargetClipRect.bottom);
	theWinPos.x = aWinClippedRect.left;
	theWinPos.y = aWinClippedRect.top;
	theWinSize.cx = max(0, int(aWinClippedRect.right - aWinClippedRect.left));
	theWinSize.cy = max(0, int(aWinClippedRect.bottom - aWinClippedRect.top));

	// Calculate component rects based on menu type
	ps.rects.clear();
	POINT aCompTopLeft =
		{ aWinPosX - theWinPos.x, aWinPosY - theWinPos.y };
	POINT aCompBotRight =
		{ aCompTopLeft.x + aWinSizeX, aCompTopLeft.y + aWinSizeY };
	// Component 0 is the entire dest rect (before clipping)
	RECT anItemRect;
	anItemRect.left = aCompTopLeft.x;
	anItemRect.top = aCompTopLeft.y;
	anItemRect.right = aCompBotRight.x;
	anItemRect.bottom = aCompBotRight.y;
	ps.rects.push_back(anItemRect);
	double aCenterX;
	bool inHorizOrder = true;

	switch(theLayout.style)
	{
	case eMenuStyle_Slots:
		if( theLayout.altLabelWidth )
		{
			if( theAlignmentX == eAlignment_Max )
			{// Align components to right edge of window
				aCompTopLeft.x = LONG(aCompBotRight.x -
					ceil(gUIScale * theLayout.sizeX));
			}
			else
			{// Restrict components to left edge of window
				aCompBotRight.x = LONG(aCompTopLeft.x +
					ceil(gUIScale * theLayout.sizeX));
			}
		}
		// fall through
	case eMenuStyle_List:
	case eMenuStyle_Columns:
		inHorizOrder = false;
		// fall through
	case eMenuStyle_Bar:
	case eMenuStyle_Grid:
		ps.rects.resize(aMenuItemCount + 1);
		for(int y = 0; y < aMenuItemYCount; ++y)
		{
			anItemRect.top = max<LONG>(aCompTopLeft.y,
				LONG(aCompTopLeft.y + gUIScale *
					(theLayout.titleHeight + y *
						(theLayout.sizeY + theLayout.gapSizeY))));
			anItemRect.bottom = aCompBotRight.y;
			if( y < aMenuItemYCount - 1 )
			{
				anItemRect.bottom = LONG(aCompTopLeft.y + gUIScale *
					(theLayout.titleHeight +
						theLayout.sizeY * (y+1) + theLayout.gapSizeY * y));
			}
			for(int x = 0; x < aMenuItemXCount; ++x)
			{
				const int aMenuItemIdx = inHorizOrder
					? y * aMenuItemXCount + x
					: x * aMenuItemYCount + y;
				if( aMenuItemIdx >= aMenuItemCount )
					continue;
				anItemRect.left = aCompTopLeft.x;
				anItemRect.right = aCompBotRight.x;
				if( x > 0 )
				{
					anItemRect.left += LONG(gUIScale *
						(theLayout.sizeX + theLayout.gapSizeX) * x);
				}
				if( x < aMenuItemXCount - 1 )
				{
					anItemRect.right = LONG(aCompTopLeft.x + gUIScale *
						(theLayout.sizeX * (x+1) + theLayout.gapSizeX * x));
				}
				ps.rects[aMenuItemIdx + 1] = anItemRect;
			}
		}
		break;
	case eMenuStyle_4Dir:
		aCenterX = (aCompTopLeft.x + aCompBotRight.x) * 0.5;
		for(u16 itemIdx = 0; itemIdx < eCmdDir_Num; ++itemIdx)
		{
			switch(itemIdx)
			{
			case eCmdDir_Left:
				anItemRect.left = aCompTopLeft.x;
				anItemRect.right =
					LONG(aCenterX - theLayout.gapSizeX * 0.5 * gUIScale);
				break;
			case eCmdDir_Right:
				anItemRect.left =
					LONG(aCenterX + theLayout.gapSizeX * 0.5 * gUIScale);
				anItemRect.right = aCompBotRight.x;
				break;
			case eCmdDir_Up:
			case eCmdDir_Down:
				anItemRect.left = LONG(floor(aCenterX -
					(gUIScale * theLayout.sizeX) * 0.5));
				anItemRect.right = LONG(ceil(aCenterX +
					(gUIScale * theLayout.sizeX) * 0.5));
				break;
			}

			switch(itemIdx)
			{
			case eCmdDir_Up:
				anItemRect.top = max<LONG>(aCompTopLeft.y,
					LONG(aCompTopLeft.y + gUIScale * theLayout.titleHeight));
				anItemRect.bottom =
					LONG(aCompTopLeft.y + gUIScale *
						(theLayout.titleHeight + theLayout.sizeY));
				break;
			case eCmdDir_Left:
			case eCmdDir_Right:
				anItemRect.top =
					LONG(aCompTopLeft.y + gUIScale *
						(theLayout.titleHeight +
							theLayout.sizeY + theLayout.gapSizeY));
				anItemRect.bottom =
					LONG(aCompTopLeft.y + gUIScale *
						(theLayout.titleHeight +
							theLayout.sizeY * 2 + theLayout.gapSizeY));
				break;
			case eCmdDir_Down:
				anItemRect.top =
					LONG(aCompTopLeft.y + gUIScale *
						(theLayout.titleHeight +
							(theLayout.sizeY + theLayout.gapSizeY) * 2));
				anItemRect.bottom = min<LONG>(aCompBotRight.y,
					LONG(aCompTopLeft.y + gUIScale *
						(theLayout.titleHeight +
							theLayout.sizeY * 3 + theLayout.gapSizeY * 2)));
				break;
			}
			ps.rects.push_back(anItemRect);
		}
		break;
	case eMenuStyle_HotspotGuide:
	case eMenuStyle_System:
		// These may reference clipped window rect as Component 1
		ps.rects.push_back(aWinClippedRect);
		break;
	}

	if( theLayout.style == eMenuStyle_Slots && theLayout.altLabelWidth )
	{// Add extra component for the alt label rect
		const u8 aBorderSize =
			getMenuItemAppearance(theMenuID, eMenuItemDrawState_Normal)
				.borderSize;
		const u8 aSelectedBorderSize =
			getMenuItemAppearance(theMenuID, eMenuItemDrawState_Selected)
				.borderSize;
		anItemRect.left = (theAlignmentX == eAlignment_Max)
			? ps.rects[0].left
			: ps.rects[1].right - aBorderSize;
		anItemRect.right = (theAlignmentX == eAlignment_Max)
			? ps.rects[1].left + aBorderSize
			: ps.rects[0].right;
		anItemRect.top = (theLayout.titleHeight > 0)
			? ps.rects[1].top
			: ps.rects[1].top + aSelectedBorderSize;
		anItemRect.bottom = (theLayout.titleHeight > 0)
			? ps.rects[1].bottom - aSelectedBorderSize * 2
			: ps.rects[1].bottom - aSelectedBorderSize;
		ps.rects.push_back(anItemRect);
	}
}


void paintMainWindowContents(HWND theWindow, bool asDisabled)
{
	PAINTSTRUCT ps;
	HDC hdc = BeginPaint(theWindow, &ps);

	RECT aRect;
	GetClientRect(theWindow, &aRect);

	// Swap to a recommended system font instead of default depracated version
	NONCLIENTMETRICS ncm;
	ncm.cbSize = sizeof(NONCLIENTMETRICS);
	SystemParametersInfo(SPI_GETNONCLIENTMETRICS,
		sizeof(NONCLIENTMETRICS), &ncm, 0);
	HFONT hOldFont = (HFONT)SelectObject(hdc,
		CreateFontIndirect(&ncm.lfMessageFont));

	const std::wstring& aWStr = widen(kAppVersionString);

	// Make sure string will actually fit with default system font
	if( LONG aFontHeight = getFontHeightToFit(
			hdc, aWStr, aRect, NULL, DT_SINGLELINE) )
	{// Need alternate font to actually fit string properly
		ncm.lfMessageFont.lfWidth = 0;
		ncm.lfMessageFont.lfHeight = aFontHeight;
		DeleteObject(SelectObject(hdc,
			CreateFontIndirect(&ncm.lfMessageFont)));
	}

	// Set to appear grayed out while window is disabled/inactive
	COLORREF oldTextColor = 0;
	if( asDisabled )
		oldTextColor = SetTextColor(hdc, RGB(128, 128, 128));

	// Draw version string centered
	DrawText(hdc, aWStr.c_str(), -1, &aRect,
		DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);

	// Cleanup
	if( asDisabled )
		SetTextColor(hdc, oldTextColor);
	DeleteObject(SelectObject(hdc, hOldFont));

	EndPaint(theWindow, &ps);
}


void flashSystemOverlayBorder()
{
	sSystemBorderFlashTimer = kSystemOverlayFlashTime;
}


void setSystemOverlayDrawHook(SystemPaintFunc theFunc)
{
	sSystemOverlayPaintFunc = theFunc;
	if( kSystemOverlayID < gFullRedrawOverlays.size() )
		gFullRedrawOverlays.set(kSystemOverlayID);
}


WindowAlphaInfo alphaInfo(int theOverlayID)
{
	const int theMenuID = Menus::activeMenuForOverlayID(theOverlayID);
	return getMenuAlphaInfo(theMenuID);
}


RECT windowLayoutRect(int theOverlayID, int theRectIndex)
{
	DBG_ASSERT(size_t(theOverlayID) < sOverlayPaintStates.size());
	DBG_ASSERT(!sOverlayPaintStates[theOverlayID].rects.empty());
	theRectIndex = min(theRectIndex,
		intSize(sOverlayPaintStates[theOverlayID].rects.size())-1);
	return sOverlayPaintStates[theOverlayID].rects[theRectIndex];
}


COLORREF transColor(int theOverlayID)
{
	const int theMenuID = Menus::activeMenuForOverlayID(theOverlayID);
	return getMenuAppearance(theMenuID).transColor;
}


int drawPriority(int theOverlayID)
{
	const int theMenuID = Menus::activeMenuForOverlayID(theOverlayID);
	return getMenuPosition(theMenuID).drawPriority;
}

} // WindowPainter
