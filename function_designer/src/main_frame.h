/********************************************************************************
 * Copyright (c) 2026 ZF Friedrichshafen AG
 * 
 * See the NOTICE file(s) distributed with this work for additional
 * information regarding copyright ownership.
 *
 * This program and the accompanying materials are made available under the
 * terms of the Apache License Version 2.0 which is available at
 * https://www.apache.org/licenses/LICENSE-2.0
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Contributors:
 *   Thomas Pfleiderer - initial function designer
 *   Thomas Pfleiderer - support 4.1, Support YAML comments, Drag & Drop, Enums in afs files added
 ********************************************************************************/
 
#ifndef AFD_MAIN_FRAME_H
#define AFD_MAIN_FRAME_H

#include <wx/wx.h>

#include <map>
#include <string>
#include <vector>

#include "function_specification.h"
#include "meta_model.h"

class wxListCtrl;
class wxNotebook;
class wxMenu;

namespace afd 
{
    static constexpr const char* kApplicationName = "AutoAPI Function Designer";
    static constexpr const char* kApplicationVersion = "Version 1.0";

    /// Main window of the AutoAPI Function Designer application.
    class MainFrame : public wxFrame 
    {
    public:
        MainFrame();

    private:
        enum 
        {
            ID_NewSpecification = wxID_HIGHEST + 1,
            ID_OpenSpecification,
            ID_RecentFiles,
            ID_RecentFilesLast = ID_RecentFiles + 9,
            ID_NoRecentFiles = ID_RecentFilesLast + 1,
            ID_SaveSpecification,
            ID_SaveSpecificationAs,
            ID_OpenMetaModel,
            ID_ShowMetaModel,
            ID_Settings,
            ID_GetVssToolsVersion,
            ID_QuickTips,            
            ID_AddVWithVspecFile,
            ID_EditEnums,
            ID_Add,
            ID_Delete,
            ID_Edit,
            ID_Validation,
            ID_Show,
            ID_CreateAPI
        };

        void BuildUi();
        bool AutoLoadMetaModel();
        void UpdateMetaModelButtonStates();

        void OnNewSpecification(wxCommandEvent& event);
        void OnOpenSpecification(wxCommandEvent& event);
        void OnDropFiles(wxDropFilesEvent& event);
        void OnRecentFileSelected(wxCommandEvent& event);
        void OnSaveSpecification(wxCommandEvent& event);
        void OnSaveSpecificationAs(wxCommandEvent& event);
        void OnOpenMetaModel(wxCommandEvent& event);
        void OnShowMetaModel(wxCommandEvent& event);
        void OnSettings(wxCommandEvent& event);
        void OnGetVssToolVersion(wxCommandEvent& event);
        void OnQuickTips(wxCommandEvent& event);      
        void OnAddWithVspecFile(wxCommandEvent& event);     
        void OnEditEnums(wxCommandEvent& event);
        void OnAdd(wxCommandEvent& event);
        void OnDelete(wxCommandEvent& event);
        void OnEdit(wxCommandEvent& event);
        void OnValidation(wxCommandEvent& event);
        void OnShow(wxCommandEvent& event);
        void OnCreateAPI(wxCommandEvent& event);
        void OnAbout(wxCommandEvent& event);   
        void OnHelp(wxCommandEvent& event);
        void OnExit(wxCommandEvent& event);
        void OnClose(wxCloseEvent& event);

        bool SelectCreateApiLanguage(wxString& selectedLanguage, wxString& languageArg);
        void LoadSpecification(const wxString& path);
        void AddRecentFile(const wxString& path);
        void RefreshRecentFiles();
        bool LoadMetaModel(const wxString& path, bool reportErrors);
        void UpdateSaveButtonState();

        bool SyntaxCheckIsOK(bool doNotShowOnSuccess, const std::string& contextMessage = "");

        void RefreshAll();
        void FillAttributes();
        void FillCollection(wxListCtrl* list, const std::string& collectionKey,
                            const std::string& interfaceTypeName);
        wxListCtrl* GetSelectedCollectionList() const;
        const char* GetSelectedCollectionKey() const;
        std::string GetSelectedInterfaceType() const;
        /// Adds the meta model fields that are missing in @p entry so that every column can be edited.
        void CompleteEntryFromMetaModel(const std::string& interfaceType, const YamlNodePtr& entry) const;
        void UpdateCollectionButtonStates();
        void UpdateTitleAndStatus();

        /// Stores the state of the specification as saved on disk (after load and save).
        void RememberSavedState();
        /// Highlights the rows and fields that differ from the saved state.
        void UpdateChangeHighlights();
        /// Short summary of the unsaved changes, e.g. "2 changed or new entries, 1 removed entry".
        wxString DescribeUnsavedChanges() const;

        FunctionSpecification m_specification;
        MetaModel   m_metaModel;
        bool m_contentChanged = false;

        /// Saved state: per collection, one signature per entry (order independent).
        std::map<std::string, std::vector<std::string>> m_savedEntries;
        std::string m_savedName;
        std::string m_savedVersion;
        std::string m_savedDescription;

        wxNotebook* m_notebook = nullptr;
        wxListCtrl* m_attributeList = nullptr;
        wxListCtrl* m_signalList = nullptr;
        wxListCtrl* m_parameterList = nullptr;
        wxListCtrl* m_schedulingList = nullptr;
        wxListCtrl* m_errorList = nullptr;
        wxTextCtrl* m_nameText = nullptr;
        wxTextCtrl* m_versionText = nullptr;
        wxTextCtrl* m_descriptionText = nullptr;
        wxStaticText* m_metaModelLabel = nullptr;
        wxButton* m_newButton = nullptr;
        wxButton* m_readButton = nullptr;
        wxMenu* m_recentFilesMenu = nullptr;
        wxButton* m_metaButton = nullptr;
        wxButton* m_showMetaModelButton = nullptr;
        wxButton* m_settingsButton = nullptr;
        wxButton* m_saveButton = nullptr;
        wxButton* m_saveAsButton = nullptr;
        wxButton* m_addWithVspecFileButton = nullptr;
        wxButton* m_editEnumsButton = nullptr;
        wxButton* m_addButton = nullptr;
        wxButton* m_deleteButton = nullptr;
        wxButton* m_editButton = nullptr;
        wxButton* m_validationButton = nullptr;
        wxButton* m_showButton = nullptr;
        wxButton* m_createAPIButton = nullptr;

        std::string GetVssToolsVersion();
        void ShowVssToolsVersion();
        static bool IsVspecAvailable();
        static wxString GetVspecExecutable();
        static wxString GetVspecUnavailableMessage();
        wxString RunVspec2Json(const wxString& vspecFile, const wxString& outputFile);
        wxString GetGitVersion(const wxString& repoDir);
        wxString GetGitTag(const wxString& repoDir);
        std::string GetGitTagAndVersion(const std::string& prefix, const wxString& repoDir);

        /// Returns the Python executable path defined at build time (AFD_PYTHON_EXECUTABLE).
        static wxString GetPythonExecutable();
        /// Returns true if the Python executable and tools/ directory are available at runtime.
        static bool IsPythonToolingAvailable();
        /// Returns a human-readable message explaining why Python tooling is unavailable.
        static wxString GetPythonUnavailableMessage();
        /// Runs a Python script from the tools/ directory synchronously.
        /// @param script   Script filename, e.g. "validate_afs.py"
        /// @param args     Additional arguments appended after the script path.
        /// @param output   Captured stdout lines.
        /// @param errors   Captured stderr lines.
        /// @return Process exit code (0 = success).
        static long RunPythonScript(const wxString& script,
                                    const wxString& args,
                                    wxArrayString&  output,
                                    wxArrayString&  errors);

        wxDECLARE_EVENT_TABLE();
    };

} // namespace afd

#endif // AFD_MAIN_FRAME_H
