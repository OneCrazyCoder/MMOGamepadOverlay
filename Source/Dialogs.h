//------------------------------------------------------------------------------
//	Originally written by Taron Millet, except where otherwise noted
//------------------------------------------------------------------------------

#pragma once

/*
	Displays dialog box windows to prompt information from the user, with
	support for controlling said dialog boxes via Gamepad input in some cases
	(aside from typing into text boxes which will still require a keyboard).
*/

#include "Common.h"

namespace Dialogs
{

struct ZERO_INIT(ProfileSelectResult)
{
	std::string newName;
	int selectedIndex;
	bool orderChanged;
	bool autoLoadRequested;
	bool showParentProfilesRequested;
	bool editProfileRequested;
	bool deleteProfileRequested;
	bool cancelled;
};
ProfileSelectResult profileSelect(
	std::vector< std::pair<std::string, bool> >& theLoadableProfiles,
	const std::vector<std::string>& theTemplateProfiles,
	int theDefaultSelection,
	bool wantsAutoLoad, bool firstRun, bool showParentProfiles);
void profileEdit(const std::vector<std::string>& theFileList, bool firstRun);

struct ZERO_INIT(CharacterSelectResult)
{
	int selectedIndex;
	bool promptAgain;
	bool preferMostRecent;
	bool cancelled;
};
CharacterSelectResult characterSelect(
	const std::vector<std::wstring>& theFoundCharacters,
	int theDefaultSelection,
	bool wantsPromptAgain,
	bool wantsMostRecentUsed);

struct ZERO_INIT(TreeViewDialogItem)
{
	std::string name;
	int parentIndex;
	bool immutable;
};
int layoutItemSelect(const std::vector<TreeViewDialogItem*>& theList);

void targetAppPath(
	std::string& thePath,
	std::string& theCommandLineParams,
	std::string& theAutoQuit);

EResult showLicenseAgreement();
void showHelpDocuments();
void showKnownIssues();

EResult editMenuCommand(
	const std::string& theLabel,
	std::string& theString,
	bool allowInsert);

std::string getString(
	const std::string& thePrompt,
	std::string theDefaultString);

void showError(
	const std::string& theError);
void showNotice(
	const std::string& theNotice,
	const std::string& theTitle = "Notice");
EResult yesNoPrompt(
	const std::string& thePrompt,
	const std::string& theTitle,
	bool skipIfTargetAppRunning = false);

} // Dialogs
