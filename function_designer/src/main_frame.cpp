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
 
#include "main_frame.h"
#include "json_signal_parser.h"
#include "meta_model.h"
#include "supervision_editor.h"
#include "validate_function.h"

#include <wx/config.h>
#include <wx/dirdlg.h>
#include <wx/file.h>
#include <wx/filedlg.h>
#include <wx/filefn.h>
#include <wx/filename.h>
#include <wx/icon.h>
#include <wx/image.h>
#include <wx/listctrl.h>
#include <wx/notebook.h>
#include <wx/stdpaths.h>
#include <wx/listbox.h>
#include <wx/textdlg.h>

#include <algorithm>
#include <array>
#include <functional>
#include <vector>
#include <regex>

namespace afd 
{
    namespace 
    {
        constexpr const char* kMetaModelFileName = "autoapiframework_meta_model.yaml";
        constexpr const char* kMetaModelFileConfigKey = "/Paths/MetaModelFile";
        constexpr const char* kMetaModelDirectoryConfigKey = "/Paths/MetaModelDirectory";
        constexpr const char* kVspecDirectoryConfigKey = "/Paths/VSpecDirectory";
        constexpr const char* kRecentFilesConfigKey = "/Paths/RecentFiles";
        constexpr const char* kCreateApiLanguageConfigKey = "/CreateAPI/Language";
        constexpr const char* kCreateApiDefaultLanguageConfigKey = "/CreateAPI/DefaultLanguage";
        constexpr std::array<const char*, 3> kCreateApiLanguages = {"C++", "C", "Rust"};
        constexpr const char* kCreateApiOutputDirConfigKey = "/CreateAPI/OutputDirectory";
        constexpr const char* kCreateApiEnumsDirConfigKey = "/CreateAPI/EnumsDirectory";
        constexpr const char* kDisableSyntaxCheckBeforeSavingConfigKey = "/Settings/DisableSyntaxCheckBeforeSaving";
        constexpr const char* kLogoFileName = "autoapiframework_logo.png";
        constexpr const char* kLogoFileNameLarge = "autoapiframework_logo_large.png";		
        constexpr const char* kIconFileName = "autoapiframework_icon.png";
        constexpr const char* kHelpUrl = "https://eclipse-autoapiframework.github.io/autoapiframework/main/";      
        constexpr int kFirstColumnWidth = 25;
        constexpr int kMinColumnWidth = 90;
        constexpr int kMaxColumnWidth = 320;
        constexpr int kMaxRecentFiles = 10;

        wxString ToWx(const std::string& text) { return wxString::FromUTF8(text.c_str()); }

        std::string ToStd(const wxString& text) { return std::string(text.utf8_str()); }

        bool IsSyntaxCheckDisabledBeforeSaving()
        {
            bool disabled = false;
            wxConfigBase::Get()->Read(kDisableSyntaxCheckBeforeSavingConfigKey, &disabled, false);
            return disabled;
        }

        wxString FindRuntimeFile(const char* fileName)
        {
            wxFileName executable(wxStandardPaths::Get().GetExecutablePath());
            const wxString executableDirectory = executable.GetPath();
            const wxString candidates[] = {
                wxFileName(executableDirectory, fileName).GetFullPath(),
                wxFileName(wxGetCwd(), fileName).GetFullPath(),
                wxFileName(wxGetCwd() + "/..", fileName).GetFullPath(),
                wxFileName(wxGetCwd() + "/function_designer", fileName).GetFullPath()};

            for (const wxString& candidate : candidates)
            {
                if (wxFileName::FileExists(candidate))
                {
                    return candidate;
                }
            }
            return wxEmptyString;
        }

        /// Single line preview of a possibly multi line scalar.
        wxString OneLine(const std::string& text) 
        {
            wxString value = ToWx(text);
            value.Replace("\n", " ");
            value.Replace("\t", " ");
            return value;
        }

        /// Background of rows and fields that differ from the saved file (light yellow:
        /// a change, not an error).
        wxColour ChangedColour() { return wxColour(255, 243, 190); }

        /// The collections that are compared with the saved file.
        const std::vector<std::string>& ComparedCollections()
        {
            static const std::vector<std::string> keys = {
                FunctionSpecification::kDataInterfacesKey, FunctionSpecification::kParametersKey,
                FunctionSpecification::kSchedulingKey, FunctionSpecification::kErrorsKey};
            return keys;
        }

        /// Text signature of a YAML node: keys and values only, without comments and layout.
        std::string NodeSignature(const YamlNodePtr& node)
        {
            if (!node)
            {
                return "~";
            }
            if (node->IsScalar())
            {
                return "s" + std::to_string(node->GetScalar().size()) + ":" + node->GetScalar();
            }
            std::string result;
            if (node->IsMap())
            {
                result = "{";
                for (const auto& entry : node->GetMap())
                {
                    result += std::to_string(entry.first.size()) + ":" + entry.first + "=" +
                              NodeSignature(entry.second) + ";";
                }
                return result + "}";
            }
            result = "[";
            for (const YamlNodePtr& item : node->GetSequence())
            {
                result += NodeSignature(item) + ";";
            }
            return result + "]";
        }

        /// For every entry: true if it is new or changed compared with the saved entries.
        /// Entries are matched by content, so moving or removing an entry does not mark the
        /// others. @p removed receives the number of saved entries that no longer exist
        /// (an edited entry counts as changed, not as removed + new).
        std::vector<bool> ChangedEntries(const std::vector<YamlNodePtr>& entries,
                                         std::vector<std::string> saved, std::size_t& removed)
        {
            std::vector<bool> changed;
            changed.reserve(entries.size());
            std::size_t changedCount = 0;
            for (const YamlNodePtr& entry : entries)
            {
                const auto match = std::find(saved.begin(), saved.end(), NodeSignature(entry));
                if (match != saved.end())
                {
                    saved.erase(match);
                    changed.push_back(false);
                }
                else
                {
                    changed.push_back(true);
                    ++changedCount;
                }
            }
            removed = saved.size() > changedCount ? saved.size() - changedCount : 0;
            return changed;
        }

        wxString CellValue(const YamlNodePtr& entry, const std::string& key)
        {
            if (!entry || !entry->IsMap()) 
            {
                return wxEmptyString;
            }
            YamlNodePtr value = entry->Find(key);
            if (!value && key == kQualityCodeKey)
            {
                const YamlNodePtr companion = entry->Find(kRuntimeCompanionKey);
                value = companion ? companion->Find(key) : nullptr;
                if (value && value->IsMap())
                {
                    return OneLine(value->ScalarOf(kQualityNameKey));
                }
            }
            if (!value) 
            {
                return wxEmptyString;
            }
            if (key == kExecutionResultKey && value->IsMap())
            {
                return OneLine(value->ScalarOf(kExecutionResultTypeKey));
            }
            if (key == kSupervisionKey && value->IsMap())
            {
                return OneLine(value->ScalarOf(kSupervisionRequiredKey));
            }
            if (value->IsScalar()) 
            {
                return OneLine(value->GetScalar());
            }
            if (value->IsSequence()) 
            {
                wxString joined;
                for (const YamlNodePtr& item : value->GetSequence()) 
                {
                    if (item && item->IsScalar()) 
                    {
                        if (!joined.empty()) 
                        {
                            joined += ", ";
                        }
                        joined += OneLine(item->GetScalar());
                    }
                }
                return joined;
            }
            return "<map>";
        }

        wxListCtrl* CreateReportList(wxWindow* parent) 
        {
            return new wxListCtrl(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                                wxLC_REPORT | wxLC_SINGLE_SEL | wxLC_HRULES | wxLC_VRULES);
        }

        void AutoSizeColumns(wxListCtrl* list) 
        {
            for (int column = 0; column < list->GetColumnCount(); ++column) 
            {
                list->SetColumnWidth(column, wxLIST_AUTOSIZE);
                const int contentWidth = list->GetColumnWidth(column);
                list->SetColumnWidth(column, wxLIST_AUTOSIZE_USEHEADER);
                int width = std::max(contentWidth, list->GetColumnWidth(column));
                if(column == 0)
                {
                    width = std::max(kFirstColumnWidth, std::min(width, kMaxColumnWidth));
                }
                else
                {
                    width = std::max(kMinColumnWidth, std::min(width, kMaxColumnWidth));
                }
                list->SetColumnWidth(column, width);
            }
        }
    } // namespace

    wxBEGIN_EVENT_TABLE(MainFrame, wxFrame)
        EVT_BUTTON(MainFrame::ID_NewSpecification, MainFrame::OnNewSpecification)
        EVT_BUTTON(MainFrame::ID_OpenSpecification, MainFrame::OnOpenSpecification)
        EVT_DROP_FILES(MainFrame::OnDropFiles)
        EVT_MENU_RANGE(MainFrame::ID_RecentFiles, MainFrame::ID_RecentFilesLast,
                       MainFrame::OnRecentFileSelected)
        EVT_BUTTON(MainFrame::ID_SaveSpecification, MainFrame::OnSaveSpecification)
        EVT_BUTTON(MainFrame::ID_SaveSpecificationAs, MainFrame::OnSaveSpecificationAs)
        EVT_BUTTON(MainFrame::ID_OpenMetaModel, MainFrame::OnOpenMetaModel)
        EVT_BUTTON(MainFrame::ID_ShowMetaModel, MainFrame::OnShowMetaModel)
        EVT_BUTTON(MainFrame::ID_Settings, MainFrame::OnSettings)
        EVT_BUTTON(MainFrame::ID_AddVWithVspecFile, MainFrame::OnAddWithVspecFile)
        EVT_BUTTON(MainFrame::ID_EditEnums, MainFrame::OnEditEnums)
        EVT_BUTTON(MainFrame::ID_Add, MainFrame::OnAdd)
        EVT_BUTTON(MainFrame::ID_Delete, MainFrame::OnDelete)
        EVT_BUTTON(MainFrame::ID_Edit, MainFrame::OnEdit)
        EVT_BUTTON(MainFrame::ID_Validation, MainFrame::OnValidation)
        EVT_BUTTON(MainFrame::ID_Show, MainFrame::OnShow)
        EVT_BUTTON(MainFrame::ID_CreateAPI, MainFrame::OnCreateAPI)
        EVT_MENU(MainFrame::ID_NewSpecification, MainFrame::OnNewSpecification)
        EVT_MENU(MainFrame::ID_OpenSpecification, MainFrame::OnOpenSpecification)
        EVT_MENU(MainFrame::ID_SaveSpecificationAs, MainFrame::OnSaveSpecificationAs)
        EVT_MENU(MainFrame::ID_OpenMetaModel, MainFrame::OnOpenMetaModel)
        EVT_MENU(MainFrame::ID_ShowMetaModel, MainFrame::OnShowMetaModel)
        EVT_MENU(MainFrame::ID_Settings, MainFrame::OnSettings)
        EVT_MENU(wxID_ABOUT, MainFrame::OnAbout)
        EVT_MENU(MainFrame::ID_GetVssToolsVersion, MainFrame::OnGetVssToolVersion)
        EVT_MENU(MainFrame::ID_QuickTips, MainFrame::OnQuickTips)
        EVT_MENU(wxID_HELP, MainFrame::OnHelp)
        EVT_MENU(wxID_EXIT, MainFrame::OnExit)
        EVT_CLOSE(MainFrame::OnClose)
    wxEND_EVENT_TABLE()

    MainFrame::MainFrame()
        : wxFrame(nullptr, wxID_ANY, kApplicationName, wxDefaultPosition, wxSize(1200, 750)) 
    {
#ifdef __WXMSW__
        SetIcon(wxIcon("IDI_APP_ICON", wxBITMAP_TYPE_ICO_RESOURCE));
#endif
#ifdef __WXGTK__
        wxIcon appIcon(FindRuntimeFile(kIconFileName), wxBITMAP_TYPE_PNG);
        if (appIcon.IsOk())
        {
            SetIcon(appIcon);
        }
#endif
        DragAcceptFiles(true);
        BuildUi();
        RefreshRecentFiles();
        AutoLoadMetaModel();
        UpdateMetaModelButtonStates();
        UpdateTitleAndStatus();
    }

    void MainFrame::BuildUi() 
    {
        wxMenu* fileMenu = new wxMenu();
        fileMenu->Append(ID_NewSpecification, "&New function specification\tCtrl-N");
        fileMenu->Append(ID_OpenSpecification, "&Read function specification...\tCtrl-O");
        m_recentFilesMenu = new wxMenu();
        fileMenu->AppendSubMenu(m_recentFilesMenu, "Recent files");
        fileMenu->AppendSeparator();
        fileMenu->Append(ID_SaveSpecification, "&Save function specification\tCtrl-S");
        fileMenu->Enable(ID_SaveSpecification, false);        
        fileMenu->Append(ID_SaveSpecificationAs, "&Write function specification as...\tCtrl-W");
        fileMenu->Enable(ID_SaveSpecificationAs, false);
        fileMenu->AppendSeparator();
        fileMenu->Append(ID_OpenMetaModel, "Load &meta model...");
        fileMenu->Append(ID_ShowMetaModel, "Show meta model");
        fileMenu->AppendSeparator();
        fileMenu->Append(wxID_EXIT);

        wxMenu* settingsMenu = new wxMenu();        
        settingsMenu->Append(ID_Settings, "&Settings...");

        wxMenu* helpMenu = new wxMenu();
        helpMenu->Append(wxID_ABOUT);
        helpMenu->Append(ID_GetVssToolsVersion, "Get vss-tools version");
        helpMenu->Append(ID_QuickTips, "Quick Tips...");
        helpMenu->Append(wxID_HELP, "&Help...");

        wxMenuBar* menuBar = new wxMenuBar();
        menuBar->Append(fileMenu, "&File");
        menuBar->Append(settingsMenu, "&Settings...");
        menuBar->Append(helpMenu, "&Help");
        SetMenuBar(menuBar);

        CreateStatusBar(2);
        int widths[] = { -2, -1 }; // first field gets 2/3, second gets 1/3
        GetStatusBar()->SetStatusWidths(2, widths);

        wxPanel* panel = new wxPanel(this);
        wxBoxSizer* mainSizer = new wxBoxSizer(wxVERTICAL);

        wxBoxSizer* buttonSizer = new wxBoxSizer(wxHORIZONTAL);
        m_newButton = new wxButton(panel, ID_NewSpecification, "New");
        m_readButton = new wxButton(panel, ID_OpenSpecification, "Read .afs file");
        m_saveButton = new wxButton(panel, ID_SaveSpecification, "Save");
        m_saveButton->Enable(false);
        m_saveAsButton = new wxButton(panel, ID_SaveSpecificationAs, "Save as...");
        m_saveAsButton->Enable(false);
        m_metaButton = new wxButton(panel, ID_OpenMetaModel, "Load meta model...");
        m_showMetaModelButton = new wxButton(panel, ID_ShowMetaModel, "Show meta model");
        m_settingsButton = new wxButton(panel, ID_Settings, "Settings...");
        m_metaModelLabel = new wxStaticText(panel, wxID_ANY, "Meta model: <not loaded>");

        buttonSizer->Add(m_newButton, 0, wxALL, 5);
        buttonSizer->Add(m_readButton, 0, wxALL, 5);
        buttonSizer->Add(m_saveButton, 0, wxALL, 5);
        buttonSizer->Add(m_saveAsButton, 0, wxALL, 5);
        buttonSizer->Add(m_metaButton, 0, wxALL, 5);
        buttonSizer->Add(m_showMetaModelButton, 0, wxALL, 5);
        buttonSizer->Add(m_settingsButton, 0, wxALL, 5);
        buttonSizer->AddStretchSpacer();
        buttonSizer->Add(m_metaModelLabel, 0, wxALIGN_CENTER_VERTICAL | wxALL, 5);
        wxImage logoImage(FindRuntimeFile(kLogoFileName), wxBITMAP_TYPE_PNG);
        if (logoImage.IsOk())
        {
            const int logoHeight = 55;
            const int logoWidth = logoImage.GetWidth() * logoHeight / logoImage.GetHeight();
            logoImage = logoImage.Scale(logoWidth, logoHeight, wxIMAGE_QUALITY_HIGH);
            buttonSizer->Add(new wxStaticBitmap(panel, wxID_ANY, wxBitmap(logoImage)), 0,
                            wxALIGN_CENTER_VERTICAL | wxLEFT | wxRIGHT, 8);
        }
        mainSizer->Add(buttonSizer, 0, wxEXPAND);

        wxBoxSizer* editButtonSizer = new wxBoxSizer(wxHORIZONTAL);
        m_editEnumsButton = new wxButton(panel, ID_EditEnums, "Edit enums");
        m_editEnumsButton->Enable(false);
        m_addWithVspecFileButton = new wxButton(panel, ID_AddVWithVspecFile, "Add by vspec file");
        m_addWithVspecFileButton->Enable(false);
        m_addButton = new wxButton(panel, ID_Add, "Add");
        m_addButton->Enable(false);
        m_deleteButton = new wxButton(panel, ID_Delete, "Delete");
        m_deleteButton->Enable(false);
        m_editButton = new wxButton(panel, ID_Edit, "Edit");
        m_editButton->Enable(false);
        m_validationButton = new wxButton(panel, ID_Validation, "Syntax check");
        m_validationButton->Enable(false);
        m_showButton = new wxButton(panel, ID_Show, "Show");
        m_showButton->Enable(false);
        m_createAPIButton = new wxButton(panel, ID_CreateAPI, "Create API");
        m_createAPIButton->Enable(false);
        editButtonSizer->Add(m_editEnumsButton, 0, wxALL, 5);
        editButtonSizer->Add(m_addWithVspecFileButton, 0, wxALL, 5);
        editButtonSizer->Add(m_addButton, 0, wxALL, 5);
        editButtonSizer->Add(m_deleteButton, 0, wxALL, 5);
        editButtonSizer->Add(m_editButton, 0, wxALL, 5);
        editButtonSizer->Add(m_validationButton, 0, wxALL, 5);
        editButtonSizer->Add(m_showButton, 0, wxALL, 5);
        editButtonSizer->Add(m_createAPIButton, 0, wxALL, 5);
        mainSizer->Add(editButtonSizer, 0, wxEXPAND);

        m_notebook = new wxNotebook(panel, wxID_ANY);

        wxPanel* attributePage = new wxPanel(m_notebook);
        m_attributeList = CreateReportList(attributePage);
        m_nameText = new wxTextCtrl(attributePage, wxID_ANY);
        m_versionText = new wxTextCtrl(attributePage, wxID_ANY);
        m_descriptionText = new wxTextCtrl(attributePage, wxID_ANY, wxEmptyString, wxDefaultPosition,
                                        wxSize(-1, 140), wxTE_MULTILINE | wxTE_BESTWRAP);
        m_nameText->Bind(wxEVT_TEXT, [this](wxCommandEvent&)
        {
            if (!m_specification.IsLoaded())
            {
                return;
            }
            m_specification.SetName(ToStd(m_nameText->GetValue()));
            m_contentChanged = true;
            UpdateSaveButtonState();
        });
        m_versionText->Bind(wxEVT_TEXT, [this](wxCommandEvent&)
        {
            if (!m_specification.IsLoaded())
            {
                return;
            }
            m_specification.SetVersion(ToStd(m_versionText->GetValue()));
            m_contentChanged = true;
            UpdateSaveButtonState();
        });
        m_descriptionText->Bind(wxEVT_TEXT, [this](wxCommandEvent&)
        {
            if (!m_specification.IsLoaded())
            {
                return;
            }
            m_specification.SetDescription(ToStd(m_descriptionText->GetValue()));
            m_contentChanged = true;
            UpdateSaveButtonState();
        });
        wxBoxSizer* attributeSizer = new wxBoxSizer(wxVERTICAL);
        wxFlexGridSizer* editableAttributes = new wxFlexGridSizer(2, 5, 5);
        editableAttributes->AddGrowableCol(1, 1);
        editableAttributes->Add(new wxStaticText(attributePage, wxID_ANY, "Name"), 0,
                                wxALIGN_CENTER_VERTICAL);
        editableAttributes->Add(m_nameText, 1, wxEXPAND);
        editableAttributes->Add(new wxStaticText(attributePage, wxID_ANY, "Version"), 0,
                                wxALIGN_CENTER_VERTICAL);
        editableAttributes->Add(m_versionText, 1, wxEXPAND);
        attributeSizer->Add(editableAttributes, 0, wxEXPAND | wxALL, 5);
        attributeSizer->Add(new wxStaticText(attributePage, wxID_ANY, "Attributes (read only)"), 0, wxLEFT | wxTOP, 5);
        attributeSizer->Add(m_attributeList, 1, wxEXPAND | wxALL, 5);
        attributeSizer->Add(new wxStaticText(attributePage, wxID_ANY, "Description"), 0, wxLEFT, 5);
        attributeSizer->Add(m_descriptionText, 0, wxEXPAND | wxALL, 5);
        attributePage->SetSizer(attributeSizer);

        auto makeListPage = [this](wxListCtrl** target) 
        {
            wxPanel* page = new wxPanel(m_notebook);
            *target = CreateReportList(page);
            wxBoxSizer* sizer = new wxBoxSizer(wxVERTICAL);
            sizer->Add(*target, 1, wxEXPAND | wxALL, 5);
            page->SetSizer(sizer);
            return page;
        };

        wxPanel* signalPage = makeListPage(&m_signalList);
        wxPanel* parameterPage = makeListPage(&m_parameterList);
        wxPanel* schedulingPage = makeListPage(&m_schedulingList);
        wxPanel* errorPage = makeListPage(&m_errorList);
        auto bindEditButtonState = [this](wxListCtrl* list)
        {
            list->Bind(wxEVT_LIST_ITEM_SELECTED, [this](wxListEvent&)
            {
                UpdateCollectionButtonStates();
            });
            list->Bind(wxEVT_LIST_ITEM_DESELECTED, [this](wxListEvent&)
            {
                UpdateCollectionButtonStates();
            });
            list->Bind(wxEVT_LIST_ITEM_ACTIVATED, [this, list](wxListEvent& event)
            {
                if (list->GetSelectedItemCount() == 1)
                {
                    wxCommandEvent editEvent(wxEVT_BUTTON, ID_Edit);
                    OnEdit(editEvent);
                }
                else
                {
                    event.Skip();
                }
            });
        };
        bindEditButtonState(m_signalList);
        bindEditButtonState(m_parameterList);
        bindEditButtonState(m_schedulingList);
        bindEditButtonState(m_errorList);

        m_notebook->AddPage(attributePage, "Attributes", true);
        m_notebook->AddPage(signalPage, "Signal collection");
        m_notebook->AddPage(parameterPage, "Parameter collection");
        m_notebook->AddPage(schedulingPage, "Scheduling collection");
        m_notebook->AddPage(errorPage, "Error collection");
        m_notebook->Bind(wxEVT_NOTEBOOK_PAGE_CHANGED, [this](wxBookCtrlEvent& event)
        {
            UpdateCollectionButtonStates();
            event.Skip();
        });

        mainSizer->Add(m_notebook, 1, wxEXPAND | wxALL, 5);
        panel->SetSizer(mainSizer);

        m_attributeList->AppendColumn("Attribute", wxLIST_FORMAT_LEFT, 260);
        m_attributeList->AppendColumn("Value", wxLIST_FORMAT_LEFT, 600);
    }

    bool MainFrame::AutoLoadMetaModel() 
    {
        wxFileName executable(wxStandardPaths::Get().GetExecutablePath());
        const wxString exeDir = executable.GetPath();

        wxString configuredMetaModelFile;
        wxConfigBase::Get()->Read(kMetaModelFileConfigKey, &configuredMetaModelFile);
        if (!configuredMetaModelFile.empty() && wxFileName::FileExists(configuredMetaModelFile))
        {
            if (LoadMetaModel(configuredMetaModelFile, true) && m_metaModel.IsLoaded())
            {
                return true;
            }
        }

        wxString configuredDirectory;
        wxConfigBase::Get()->Read(kMetaModelDirectoryConfigKey, &configuredDirectory);
        if (!configuredDirectory.empty())
        {
            const wxString configuredPath = wxFileName(configuredDirectory, kMetaModelFileName).GetFullPath();
            if (wxFileName::FileExists(configuredPath))
            {
                if (m_metaModel.IsLoaded())
                {                    
                    return true;
                }
            }
        }

        const wxString candidates[] = 
        {
            wxFileName(exeDir, kMetaModelFileName).GetFullPath(),
            wxFileName(exeDir + "/..", kMetaModelFileName).GetFullPath(),
            wxFileName(exeDir + "/../..", kMetaModelFileName).GetFullPath(),
            wxFileName(exeDir + "/../../..", kMetaModelFileName).GetFullPath(),
            wxFileName(wxGetCwd(), kMetaModelFileName).GetFullPath(),
            wxFileName(wxGetCwd() + "/..", kMetaModelFileName).GetFullPath(),
            wxFileName(wxGetCwd() + "/function_designer", kMetaModelFileName).GetFullPath()
        };

        for (const wxString& candidate : candidates) 
        {
            if (wxFileName::FileExists(candidate)) 
            {
                if (!LoadMetaModel(candidate, true))
                {
                    continue;
                }
                if (m_metaModel.IsLoaded()) 
                {
                    return true;
                }
            }
        }

        return false;
    }

    void MainFrame::OnNewSpecification(wxCommandEvent&)
    {
        if (m_specification.IsLoaded())
        {
            return;
        }

        m_specification.New(m_metaModel.GetName(), m_metaModel.GetVersion());
        m_contentChanged = true;
        m_newButton->Enable(false);
        GetMenuBar()->Enable(ID_NewSpecification, false);
        m_saveAsButton->Enable(true);
        GetMenuBar()->Enable(ID_SaveSpecification, m_contentChanged);          
        GetMenuBar()->Enable(ID_SaveSpecificationAs, true);		
        m_showButton->Enable(true);
        GetMenuBar()->Enable(ID_ShowMetaModel, true);			
        m_validationButton->Enable(true);        
		m_createAPIButton->Enable(true);
        RefreshAll();
        UpdateTitleAndStatus();
    }

    void MainFrame::OnOpenSpecification(wxCommandEvent&) 
    {
        wxFileDialog dialog(this, "Read function specification", wxEmptyString, wxEmptyString,
                            "Function specification (*.afs;*.afs)|*.afs;*.afs|"
                            "Function specification (*.afs.yaml;*.afs.yaml)|*.afs.yaml;*.afs.yaml|"
                            "YAML files (*.yaml;*.yml)|*.yaml;*.yml|All files (*.*)|*.*",
                            wxFD_OPEN | wxFD_FILE_MUST_EXIST);
        if (dialog.ShowModal() == wxID_CANCEL) 
        {
            return;
        }
        LoadSpecification(dialog.GetPath());
    }

    void MainFrame::OnDropFiles(wxDropFilesEvent& event)
    {
        if (event.GetNumberOfFiles() > 1)
        {
            wxMessageBox("Drop one function specification at a time.", kApplicationName,
                         wxOK | wxICON_INFORMATION, this);
            return;
        }
        if (event.GetNumberOfFiles() == 1)
        {
            LoadSpecification(event.GetFiles()[0]);
        }
    }

    void MainFrame::OnRecentFileSelected(wxCommandEvent& event)
    {
        const long index = event.GetId() - ID_RecentFiles;
        wxString path;
        if (index >= 0 &&
            wxConfigBase::Get()->Read(wxString(kRecentFilesConfigKey) + "/" +
                                      wxString::Format("%ld", index), &path) &&
            !path.empty())
        {
            LoadSpecification(path);
        }
        RefreshRecentFiles();
    }

    void MainFrame::OnSaveSpecification(wxCommandEvent& e)
    {
        if (!m_specification.IsLoaded())
        {
            return;
        }
        if (!IsSyntaxCheckDisabledBeforeSaving() && !SyntaxCheckIsOK(true, "Not saved! "))
        {
            return;
        }

        const wxString path = ToWx(m_specification.GetSourcePath());
        if (path.IsEmpty())
        {
            OnSaveSpecificationAs(e);
            return;
        }
        
        std::string error;
        if (!m_specification.Save(ToStd(path), error))
        {
            wxMessageBox("Could not write file:\n\n" + ToWx(error), kApplicationName,
                        wxOK | wxICON_ERROR, this);
            return;
        }
        m_contentChanged = false;
        RememberSavedState();
        UpdateSaveButtonState();
        AddRecentFile(path);
        SetStatusText("Written: " + path, 0);
    }

    void MainFrame::OnSaveSpecificationAs(wxCommandEvent&) 
    {
        if (!m_specification.IsLoaded()) 
        {
            wxMessageBox("Read a function specification first.", kApplicationName,
                        wxOK | wxICON_INFORMATION, this);
            return;
        }
        if (!IsSyntaxCheckDisabledBeforeSaving() && !SyntaxCheckIsOK(true))
        {
            return;
        }

        wxFileName source(ToWx(m_specification.GetSourcePath()));
        wxString suggested = source.GetFullName();
        const wxString suffix = ".afs";
        if(suggested.IsEmpty())
        {
            suggested = "untitled" + suffix;
        }
        else if (suggested.EndsWith(".afs") || suggested.EndsWith(".afs")) 
        {
            suggested = suggested.Left(suggested.length() - suffix.length()) + "_copy" + suffix;
        } 
        else if (suggested.EndsWith(".afs.yaml") || suggested.EndsWith(".afs.yaml")) 
        {
            suggested = suggested.Left(suggested.length() - wxString(".afs.yaml").length()) + "_copy" + suffix;
        } 
        else 
        {
            suggested += "_copy" + suffix;
        }

        wxFileDialog dialog(this, "Write function specification as", source.GetPath(), suggested,
                            "Function specification (*.afs)|*.afs|All files (*.*)|*.*",
                            wxFD_SAVE | wxFD_OVERWRITE_PROMPT);
        if (dialog.ShowModal() == wxID_CANCEL) 
        {
            return;
        }

        std::string error;
        if (!m_specification.Save(ToStd(dialog.GetPath()), error)) 
        {
            wxMessageBox("Could not write file:\n\n" + ToWx(error), kApplicationName,
                        wxOK | wxICON_ERROR, this);
            return;
        }
        m_contentChanged = false;
        RememberSavedState();
        UpdateSaveButtonState();
        AddRecentFile(dialog.GetPath());
        SetStatusText("Written: " + dialog.GetPath(), 0);
    }

    void MainFrame::OnOpenMetaModel(wxCommandEvent&) 
    {
        auto isLoaded = m_metaModel.IsLoaded();
        wxString configuredMetaModelFile;
        wxConfigBase::Get()->Read(kMetaModelFileConfigKey, &configuredMetaModelFile);
        wxFileName configuredFile(configuredMetaModelFile);
        const wxString initialDirectory = configuredFile.IsOk() ? configuredFile.GetPath() : wxString();
        const wxString initialFileName = configuredFile.IsOk() ? configuredFile.GetFullName() : wxString(kMetaModelFileName);
        wxFileDialog dialog(this, "Load meta model", initialDirectory, initialFileName,
                            "YAML files (*.yaml;*.yml)|*.yaml;*.yml|All files (*.*)|*.*",
                            wxFD_OPEN | wxFD_FILE_MUST_EXIST);
        if (dialog.ShowModal() == wxID_CANCEL) 
        {
            return;
        }
        if (LoadMetaModel(dialog.GetPath(), true))
        {
            if (m_metaModel.IsLoaded())
            {
                wxConfigBase::Get()->Write(kMetaModelFileConfigKey, dialog.GetPath());
                wxConfigBase::Get()->Flush();
                if (isLoaded)
                {
                    wxMessageBox("Meta model reloaded successfully.", kApplicationName,
                                wxOK | wxICON_INFORMATION, this);
                }
            }
            SetStatusText(m_metaModel.IsLoaded() ? "Meta model loaded" : "No meta model", 1);

            UpdateMetaModelButtonStates();
            RefreshAll();
        }
    }

    void MainFrame::OnSettings(wxCommandEvent&)
    {
        wxConfigBase* config = wxConfigBase::Get();
        wxString metaModelFile = kMetaModelFileName;
        wxString vspecDirectory;
        wxString apiOutputDirectory;
        wxString defaultLanguage;
        bool disableSyntaxCheckBeforeSaving = false;
        config->Read(kMetaModelFileConfigKey, &metaModelFile);
        config->Read(kVspecDirectoryConfigKey, &vspecDirectory);
        config->Read(kCreateApiOutputDirConfigKey, &apiOutputDirectory);
        config->Read(kCreateApiDefaultLanguageConfigKey, &defaultLanguage);
        config->Read(kDisableSyntaxCheckBeforeSavingConfigKey, &disableSyntaxCheckBeforeSaving, false);

        MetaModel metaModel;
        std::string metaModelVersion = "unknown";
        std::string error;
        if (metaModel.Load(ToStd(metaModelFile), error)) 
        {
            metaModelVersion = metaModel.GetVersion();
        }

        wxDialog dialog(this, wxID_ANY, "Settings", wxDefaultPosition, wxDefaultSize,
                        wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER);
        wxBoxSizer* dialogSizer = new wxBoxSizer(wxVERTICAL);
        wxFlexGridSizer* fields = new wxFlexGridSizer(4, 8, 8);
        fields->AddGrowableCol(1, 1);

        wxTextCtrl* metaModelControl = new wxTextCtrl(&dialog, wxID_ANY, metaModelFile);
        wxTextCtrl* vspecControl = new wxTextCtrl(&dialog, wxID_ANY, vspecDirectory);
        wxTextCtrl* apiOutputControl = new wxTextCtrl(&dialog, wxID_ANY, apiOutputDirectory);
        wxCheckBox* disableSyntaxCheckControl = new wxCheckBox(
            &dialog, wxID_ANY, "Syntax check disabled before saving the file.");
        disableSyntaxCheckControl->SetValue(disableSyntaxCheckBeforeSaving);
        wxBoxSizer* languageSizer = new wxBoxSizer(wxHORIZONTAL);
        languageSizer->Add(new wxStaticText(&dialog, wxID_ANY, "Default API language:"),
                           0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 12);
        std::array<wxCheckBox*, kCreateApiLanguages.size()> languageControls;
        bool validDefaultLanguage = defaultLanguage.IsEmpty();
        for (size_t i = 0; i < kCreateApiLanguages.size(); ++i)
        {
            languageControls[i] = new wxCheckBox(&dialog, wxID_ANY, kCreateApiLanguages[i]);
            const bool selected = defaultLanguage == kCreateApiLanguages[i];
            languageControls[i]->SetValue(selected);
            validDefaultLanguage = validDefaultLanguage || selected;
            languageSizer->Add(languageControls[i], 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 12);
        }
        for (wxCheckBox* control : languageControls)
        {
            control->Bind(wxEVT_CHECKBOX, [languageControls, control](wxCommandEvent&)
            {
                if (control->GetValue())
                {
                    for (wxCheckBox* other : languageControls)
                    {
                        if (other != control)
                        {
                            other->SetValue(false);
                        }
                    }
                }
            });
        }
        if (!validDefaultLanguage)
        {
            wxMessageBox("The configured default API language is invalid. Select a language "
                         "or leave all options unchecked to choose each time.",
                         kApplicationName, wxOK | wxICON_WARNING, this);
        }
        wxStaticText* metaModelVersionLabel = new wxStaticText(&dialog, wxID_ANY, metaModelVersion);    
        
        wxString vspecVersion = ToWx(GetGitTagAndVersion("VSS version: ", vspecDirectory));
        wxStaticText* vspecVersionLabel = new wxStaticText(&dialog, wxID_ANY, vspecVersion.IsEmpty() ? "Version: unknown" : vspecVersion);

        const auto addField = [&dialog, fields](const wxString& label, wxTextCtrl* control, bool isFile,
                                               wxStaticText* versionLabel,
                                               const std::function<wxString(const wxString&)>& getVersion)
        {
            fields->Add(new wxStaticText(&dialog, wxID_ANY, label),
                        0, wxALIGN_CENTER_VERTICAL);    
            fields->Add(control, 1, wxEXPAND);
            wxButton* browseButton = new wxButton(&dialog, wxID_ANY, "Browse...");
            browseButton->Bind(wxEVT_BUTTON, [&dialog, control, isFile, versionLabel, getVersion](wxCommandEvent&)
            {
                wxString selectedPath;
                if (isFile)
                {
                    wxFileName current(control->GetValue());
                    wxFileDialog picker(&dialog, "Select meta model", current.GetPath(), current.GetFullName(),
                                        "YAML files (*.yaml;*.yml)|*.yaml;*.yml|All files (*.*)|*.*",
                                        wxFD_OPEN | wxFD_FILE_MUST_EXIST);
                    if (picker.ShowModal() == wxID_OK)
                    {
                        selectedPath = picker.GetPath();
                    }
                }
                else
                {
                    wxDirDialog picker(&dialog, "Select folder", control->GetValue(),
                                       wxDD_DEFAULT_STYLE | wxDD_DIR_MUST_EXIST);
                    if (picker.ShowModal() == wxID_OK)
                    {
                        selectedPath = picker.GetPath();
                    }
                }

                if (!selectedPath.empty())
                {
                    control->SetValue(selectedPath);
                    if (versionLabel)
                    {
                        versionLabel->SetLabel(getVersion(selectedPath));
                    }
                    dialog.Fit();
                }
            });
            fields->Add(browseButton);
            fields->AddSpacer(1);
            if (versionLabel)
            {
                fields->AddSpacer(1);
                fields->Add(versionLabel, 0, wxALIGN_LEFT | wxBOTTOM, 4);
                fields->AddSpacer(1);
                fields->AddSpacer(1);
            }
        };

        addField("Meta model file", metaModelControl, true, metaModelVersionLabel,
                 [](const wxString& path)
                 {
                     MetaModel selectedMetaModel;
                     std::string loadError;
                     return selectedMetaModel.Load(ToStd(path), loadError)
                         ? ToWx(selectedMetaModel.GetVersion()) : "unknown";
                 });
        addField("COVESA VSS folder", vspecControl, false, vspecVersionLabel,
                 [this](const wxString& path)
                 {
                     const wxString version = ToWx(GetGitTagAndVersion("VSS version: ", path));
                     return version.IsEmpty() ? wxString("Version: unknown") : version;
                 });
        // One folder for all generated code: <folder>/<language>/<function>/api|adapter|middleware
        // and the shared enums in <folder>/<language>/common.
        addField("Generated code folder", apiOutputControl, false, nullptr,
                 [](const wxString&) { return wxString(); });

        dialogSizer->Add(fields, 1, wxEXPAND | wxALL, 12);
        dialogSizer->Add(languageSizer, 0, wxLEFT | wxRIGHT | wxBOTTOM, 12);
        dialogSizer->Add(disableSyntaxCheckControl, 0, wxLEFT | wxRIGHT | wxBOTTOM, 12);
        dialogSizer->Add(dialog.CreateSeparatedButtonSizer(wxOK | wxCANCEL), 0, wxEXPAND | wxALL, 8);
        dialog.SetSizerAndFit(dialogSizer);
        dialog.SetMinSize(wxSize(700, -1));
        dialog.CentreOnParent();
        if (dialog.ShowModal() != wxID_OK)
        {
            return;
        }

        config->Write(kMetaModelFileConfigKey, metaModelControl->GetValue());
        config->Write(kVspecDirectoryConfigKey, vspecControl->GetValue());
        config->Write(kCreateApiOutputDirConfigKey, apiOutputControl->GetValue());
        wxString selectedDefaultLanguage;
        for (size_t i = 0; i < languageControls.size(); ++i)
        {
            if (languageControls[i]->GetValue())
            {
                selectedDefaultLanguage = kCreateApiLanguages[i];
                break;
            }
        }
        config->Write(kCreateApiDefaultLanguageConfigKey, selectedDefaultLanguage);
        if (config->HasEntry(kCreateApiEnumsDirConfigKey))
        {
            config->DeleteEntry(kCreateApiEnumsDirConfigKey);  // old "Shared enums folder" setting
        }
        config->Write(kDisableSyntaxCheckBeforeSavingConfigKey, disableSyntaxCheckControl->GetValue());
        config->Flush();
        SetStatusText("Global settings updated", 0);
        if (metaModelFile != metaModelControl->GetValue())
        {
            m_metaButton->Enable(true); 
        }
    }

    void MainFrame::OnShowMetaModel(wxCommandEvent&)
    {
        if (!m_metaModel.IsLoaded())
        {
            return;
        }

        wxDialog dialog(this, wxID_ANY, "Meta model", wxDefaultPosition,
                        wxSize(900, 650), wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER);
        wxBoxSizer* sizer = new wxBoxSizer(wxVERTICAL);
        sizer->Add(new wxTextCtrl(&dialog, wxID_ANY, ToWx(m_metaModel.GetFileContent()),
                                 wxDefaultPosition, wxDefaultSize,
                                 wxTE_MULTILINE | wxTE_READONLY | wxTE_DONTWRAP),
                   1, wxEXPAND | wxALL, 8);
        sizer->Add(dialog.CreateSeparatedButtonSizer(wxOK), 0, wxEXPAND | wxALL, 8);
        dialog.SetSizer(sizer);
        dialog.CentreOnParent();
        dialog.ShowModal();
    }

    void MainFrame::OnEditEnums(wxCommandEvent&)
    {
        auto enums = m_specification.GetEnums();

        wxDialog dialog(this, wxID_ANY, "Edit enums", wxDefaultPosition, wxDefaultSize,
                        wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER);
        wxBoxSizer* sizer = new wxBoxSizer(wxVERTICAL);
        wxBoxSizer* content = new wxBoxSizer(wxHORIZONTAL);

        wxBoxSizer* leftSizer = new wxBoxSizer(wxVERTICAL);
        wxListBox* nameList = new wxListBox(&dialog, wxID_ANY, wxDefaultPosition, wxSize(220, 280));
        wxBoxSizer* nameButtons = new wxBoxSizer(wxHORIZONTAL);
        wxButton* addEnumButton = new wxButton(&dialog, wxID_ANY, "Add enum");
        wxButton* deleteEnumButton = new wxButton(&dialog, wxID_ANY, "Delete enum");
        nameButtons->Add(addEnumButton, 0, wxRIGHT, 6);
        nameButtons->Add(deleteEnumButton, 0);
        leftSizer->Add(nameList, 1, wxEXPAND | wxBOTTOM, 6);
        leftSizer->Add(nameButtons, 0);

        wxBoxSizer* rightSizer = new wxBoxSizer(wxVERTICAL);
        rightSizer->Add(new wxStaticText(&dialog, wxID_ANY, "Values (one per line)"), 0, wxBOTTOM, 4);
        wxTextCtrl* valuesText = new wxTextCtrl(&dialog, wxID_ANY, "", wxDefaultPosition,
                                                wxSize(280, 280), wxTE_MULTILINE);
        rightSizer->Add(valuesText, 1, wxEXPAND);

        content->Add(leftSizer, 0, wxEXPAND | wxRIGHT, 12);
        content->Add(rightSizer, 1, wxEXPAND);
        sizer->Add(content, 1, wxEXPAND | wxALL, 12);
        sizer->Add(dialog.CreateSeparatedButtonSizer(wxOK | wxCANCEL), 0, wxEXPAND | wxALL, 8);

        int current = wxNOT_FOUND;
        auto splitLines = [](const wxString& text)
        {
            std::vector<std::string> values;
            for (const wxString& line : wxSplit(text, '\n'))
            {
                const std::string value = ToStd(line.Strip(wxString::both));
                if (!value.empty())
                {
                    values.push_back(value);
                }
            }
            return values;
        };
        auto storeCurrent = [&]()
        {
            if (current >= 0 && current < static_cast<int>(enums.size()))
            {
                enums[current].second = splitLines(valuesText->GetValue());
            }
        };
        auto showSelection = [&](int index)
        {
            current = index;
            wxString text;
            if (index >= 0)
            {
                for (const std::string& value : enums[index].second)
                {
                    text += ToWx(value) + "\n";
                }
            }
            valuesText->SetValue(text);
            valuesText->Enable(index >= 0);
            deleteEnumButton->Enable(index >= 0);
        };

        for (const auto& entry : enums)
        {
            nameList->Append(ToWx(entry.first));
        }
        if (!enums.empty())
        {
            nameList->SetSelection(0);
        }
        showSelection(enums.empty() ? wxNOT_FOUND : 0);

        nameList->Bind(wxEVT_LISTBOX, [&](wxCommandEvent&)
        {
            storeCurrent();
            showSelection(nameList->GetSelection());
        });
        addEnumButton->Bind(wxEVT_BUTTON, [&](wxCommandEvent&)
        {
            wxTextEntryDialog nameDialog(&dialog, "Name of the new enum:", "Add enum");
            if (nameDialog.ShowModal() != wxID_OK)
            {
                return;
            }
            const std::string name = ToStd(nameDialog.GetValue().Strip(wxString::both));
            if (name.empty())
            {
                return;
            }
            for (const auto& entry : enums)
            {
                if (entry.first == name)
                {
                    wxMessageBox("Enum '" + ToWx(name) + "' already exists.", kApplicationName,
                                 wxOK | wxICON_WARNING, &dialog);
                    return;
                }
            }
            storeCurrent();
            enums.emplace_back(name, std::vector<std::string>());
            nameList->Append(ToWx(name));
            nameList->SetSelection(static_cast<int>(enums.size()) - 1);
            showSelection(static_cast<int>(enums.size()) - 1);
            valuesText->SetFocus();
        });
        deleteEnumButton->Bind(wxEVT_BUTTON, [&](wxCommandEvent&)
        {
            const int index = nameList->GetSelection();
            if (index < 0)
            {
                return;
            }
            enums.erase(enums.begin() + index);
            nameList->Delete(index);
            const int next = enums.empty() ? wxNOT_FOUND : std::min(index, static_cast<int>(enums.size()) - 1);
            if (next >= 0)
            {
                nameList->SetSelection(next);
            }
            showSelection(next);
        });

        dialog.SetSizerAndFit(sizer);
        dialog.CentreOnParent();
        if (dialog.ShowModal() != wxID_OK)
        {
            return;
        }
        storeCurrent();

        m_specification.SetEnums(enums);
        m_contentChanged = true;
        RefreshAll();
        SetStatusText(wxString::Format("Enums updated (%d)", static_cast<int>(enums.size())), 0);
    }

    void MainFrame::OnAddWithVspecFile(wxCommandEvent&)
    {
        if (!IsVspecAvailable())
        {
            wxMessageBox(GetVspecUnavailableMessage(), kApplicationName, wxOK | wxICON_WARNING, this);
            return;
        }

        const auto selectedCollection = m_notebook->GetSelection();
        if ((selectedCollection < 1) || (selectedCollection > 2))
        {
            wxMessageBox("Only for signal or parameter collections.",
                         kApplicationName, wxOK | wxICON_ERROR, this);
            return;
        }        

        wxString vspecDirectory;
        wxConfigBase::Get()->Read(kVspecDirectoryConfigKey, &vspecDirectory);

        wxFileDialog sourceDialog(this, "Select vspec file", vspecDirectory, wxEmptyString,
                                  "vspec files (*.vspec)|*.vspec|All files (*.*)|*.*",
                                  wxFD_OPEN | wxFD_FILE_MUST_EXIST);
        if (sourceDialog.ShowModal() != wxID_OK)
        {
            return;
        }

        const wxString tempJsonPath = wxFileName::CreateTempFileName("acd_vspec_");
        if (tempJsonPath.empty())
        {
            wxMessageBox("Could not create a temporary file for the vspec conversion.",
                         kApplicationName, wxOK | wxICON_ERROR, this);
            return;
        }

        const wxString result = RunVspec2Json(sourceDialog.GetPath(), tempJsonPath);
        if (result.StartsWith("ERROR:"))
        {
            wxMessageBox(result, kApplicationName, wxOK | wxICON_ERROR, this);
            wxRemoveFile(tempJsonPath);
            return;
        }

        wxFile jsonFile(tempJsonPath);
        wxString jsonContent;
        const bool readOk = jsonFile.IsOpened() && jsonFile.ReadAll(&jsonContent);
        jsonFile.Close();
        wxRemoveFile(tempJsonPath);
        if (!readOk)
        {
            wxMessageBox("Could not read the converted VSPEC JSON file.", kApplicationName,
                         wxOK | wxICON_ERROR, this);
            return;
        }

        JsonValue root;
        std::string parseError;
        if (!JsonParser().Parse(ToStd(jsonContent), root, parseError))
        {
            wxMessageBox("Could not parse VSPEC JSON:\n\n" + ToWx(parseError), kApplicationName,
                         wxOK | wxICON_ERROR, this);
            return;
        }

        std::vector<VssSignal> signals;
        FlattenVssTree(root, "", signals);
        if (signals.empty())
        {
            wxMessageBox("No signals found in the converted VSPEC JSON.", kApplicationName,
                         wxOK | wxICON_INFORMATION, this);
            return;
        }

        SelectSignalsDialog selectDialog(this, signals);
        if (selectDialog.ShowModal() != wxID_OK)
        {
            return;
        }

        const std::vector<VssSignal> selected = selectDialog.GetSelectedSignals();
        if (selected.empty())
        {
            return;
        }

        // Get fields from signals or parameter collection based on the current notebook selection
        const std::vector<std::string> fields = [&]() -> std::vector<std::string>
        {
            if (selectedCollection == 1)
            {
                return m_metaModel.ColumnsFor(kDataInterfaceTypeKey, {});
            }
            else if (selectedCollection == 2)
            {
                return m_metaModel.ColumnsFor(kParameterInterfaceTypeKey, {});
            }

            return {};
        }();

        if (fields.empty())
        {
            return;
        }

        std::size_t added = 0;
        for (const VssSignal& signal : selected)
        {
            YamlNodePtr item = YamlNode::MakeMap();
            for (const std::string& field : fields)
            {
                if (field == kQualityCodeKey)
                {
                    continue;
                }
                std::string value;
                if (field == FunctionSpecification::kNamePathKey)
                {
                    value = signal.path;
                }
                else if (field == kCovesaType)
                {
                    value = signal.type;
                }                
                else if (field == kMetaModelDataType)
                {
                    value = signal.dataType;
                }
                else if (field == kCovesaDescription)
                {
                    value = signal.description;
                }
                else if (field == kCovesaUnit)
                {
                    value = signal.unit;
                }
                else if (field == kCovesaComment)
                {
                    value = signal.comment;
                }
                else if (field == kCovesaMin)
                {
                    value = signal.min;
                }
                else if (field == kCovesaMax)
                {
                    value = signal.max;
                }
                else if (field == kCovesaAllowed)
                {
                    value = signal.allowed;
                }
                else if (field == kMetaModelDefaultValue)
                {
                    value = signal.defaultValue;
                }
                else if (field == kCovesaUuid)
                {
                    value = signal.uuid;
                }
                else if (field == kCovesaArraySize)
                {
                    value = signal.arraySize;
                }
                item->Set(field, YamlNode::MakeScalar(value));
            }
            if ((selectedCollection == 1) && m_specification.AddCollectionItem(FunctionSpecification::kDataInterfacesKey, std::move(item)))
            {
                ++added;
            }
            else if ((selectedCollection == 2) && m_specification.AddCollectionItem(FunctionSpecification::kParametersKey, std::move(item)))
            {
                ++added;
            }
            else
            {
                wxMessageBox("Could not add signals: dataInterfaces is not a sequence.",
                             kApplicationName, wxOK | wxICON_ERROR, this);
                break;
            }
        }

        if (added > 0)
        {
            m_contentChanged = true;
            RefreshAll();
            SetStatusText(wxString::Format("Added %zu signal(s)", added), 0);
        }
    }

    void MainFrame::OnAdd(wxCommandEvent&)
    {
        const char* collectionKey = GetSelectedCollectionKey();
        if (!collectionKey)
        {
            return;
        }

        const int selectedTab = m_notebook->GetSelection();
        const std::string interfaceType = selectedTab == 1 ? "Data" :
                                          selectedTab == 2 ? "Parameter" :
                                          selectedTab == 3 ? "Scheduling" : "Error";
        const std::vector<std::string> fields = m_metaModel.ColumnsFor(interfaceType, {});
        if (fields.empty())
        {
            wxMessageBox("Cannot add an item: the meta model has no fields for " + ToWx(interfaceType) + ".",
                         kApplicationName, wxOK | wxICON_ERROR, this);
            return;
        }

        wxString collectionName = m_notebook->GetPageText(m_notebook->GetSelection());
        collectionName = collectionName.BeforeFirst('(').Trim();
        collectionName.Replace(" collection", "");
        collectionName.MakeLower();
        wxDialog dialog(this, wxID_ANY, "Add " + collectionName + " item",
                wxDefaultPosition, wxDefaultSize,
                wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER);
        wxBoxSizer* sizer = new wxBoxSizer(wxVERTICAL);
        wxFlexGridSizer* fieldSizer = new wxFlexGridSizer(2, 6, 8);
        fieldSizer->AddGrowableCol(1, 1);
        std::vector<std::pair<std::string, wxTextCtrl*>> controls;
        wxTextCtrl* dataTypeControl = nullptr;
        wxTextCtrl* enumRefControl = nullptr;
        for (const std::string& field : fields)
        {
            const bool isSupervisionRequired =
                interfaceType == kSchedulingInterfaceTypeKey && field == kSupervisionKey;
            const std::string fieldName = isSupervisionRequired ? kSupervisionRequiredKey : field;
            fieldSizer->Add(new wxStaticText(&dialog, wxID_ANY, ToWx(fieldName)), 0,
                            wxALIGN_CENTER_VERTICAL);

            wxTextCtrl* control = nullptr;
            if (field == kDescriptionKey)
            {
                control = new wxTextCtrl(
                    &dialog,
                    wxID_ANY,
                    "",
                    wxDefaultPosition,
                    wxSize(-1, 100),          // height of 100 px
                    wxTE_MULTILINE);
            }
            else
            {
                control = new wxTextCtrl(&dialog, wxID_ANY);
            }

            if (interfaceType == kSchedulingInterfaceTypeKey && field == kExecutionResultKey)
            {
                if (const YamlNodePtr* type = m_metaModel.FindInterfaceType(interfaceType))
                {
                    const YamlNodePtr properties = (*type)->Find(kPropertiesKey);
                    const YamlNodePtr result = properties ? properties->Find(field) : nullptr;
                    if (result)
                    {
                        control->SetValue(ToWx(result->ScalarOf(kEnumRefKey)));
                    }
                }
                control->SetEditable(false);
            }
            else if (isSupervisionRequired)
            {
                control->SetValue(kFalseKey);
                control->SetEditable(false);
            }

            if (field == FunctionSpecification::kDataTypeKey)
            {
                dataTypeControl = control;
            }

            fieldSizer->Add(control, 1, wxEXPAND);
            controls.emplace_back(fieldName, control);

            if (field == FunctionSpecification::kDataTypeKey && dataTypeControl)
            {
                fieldSizer->Add(new wxStaticText(&dialog, wxID_ANY, ToWx(kEnumRefKey)), 0,
                                wxALIGN_CENTER_VERTICAL);
                enumRefControl = new wxTextCtrl(&dialog, wxID_ANY);
                enumRefControl->SetEditable(false);
                fieldSizer->Add(enumRefControl, 1, wxEXPAND);
                controls.emplace_back(kEnumRefKey, enumRefControl);

                dataTypeControl->Bind(wxEVT_TEXT,
                    [dataTypeControl, enumRefControl](wxEvent&)
                    {
                        wxTextCtrl* dataType = dynamic_cast<wxTextCtrl*>(dataTypeControl);
                        wxTextCtrl* textCtrl = dynamic_cast<wxTextCtrl*>(enumRefControl);
                        if (dataType && textCtrl)
                        {
                            wxString value = dataType->GetValue();
                            value = value.Trim();
                            if (value == ToWx(kEnumKey))
                            {
                                textCtrl->SetEditable(true);
                            }
                            else
                            {
                                textCtrl->SetEditable(false);
                                textCtrl->Clear();
                            }
                        }
                    });
            }
        }

        sizer->Add(fieldSizer, 1, wxEXPAND | wxALL, 12);
        sizer->Add(dialog.CreateSeparatedButtonSizer(wxOK | wxCANCEL), 0, wxEXPAND | wxALL, 8);
        dialog.SetSizerAndFit(sizer);
        dialog.SetMinSize(wxSize(450, -1));
        dialog.CentreOnParent();
        if (dialog.ShowModal() != wxID_OK)
        {
            return;
        }

        YamlNodePtr item = YamlNode::MakeMap();
        std::string dataTypeValue;
        std::string enumRefValue;
        for (const auto& control : controls)
        {
            if (control.first == FunctionSpecification::kDataTypeKey)
            {
                dataTypeValue = ToStd(control.second->GetValue());
            }
            else if (control.first == kEnumRefKey)
            {
                enumRefValue = ToStd(control.second->GetValue());
                continue;
            }
            else if (interfaceType == kSchedulingInterfaceTypeKey && control.first == kExecutionResultKey)
            {
                YamlNodePtr result = YamlNode::MakeMap();
                result->Set(kExecutionResultTypeKey, YamlNode::MakeScalar(ToStd(control.second->GetValue())));
                item->Set(control.first, std::move(result));
                continue;
            }
            else if (interfaceType == kSchedulingInterfaceTypeKey && control.first == kSupervisionRequiredKey)
            {
                YamlNodePtr supervision = YamlNode::MakeMap();
                supervision->Set(kSupervisionRequiredKey, YamlNode::MakeScalar(ToStd(control.second->GetValue())));
                item->Set(kSupervisionKey, std::move(supervision));
                continue;
            }
            else if (interfaceType == kDataInterfaceTypeKey && control.first == kQualityCodeKey)
            {
                const std::string name = ToStd(control.second->GetValue());
                if (!name.empty())
                {
                    YamlNodePtr quality = YamlNode::MakeMap();
                    quality->Set(kNameKey, YamlNode::MakeScalar(name));
                    quality->Set(kDatatypeKey, YamlNode::MakeScalar(kEnumKey));
                    quality->Set(kEnumRefKey, YamlNode::MakeScalar(kDataQualityKey));
                    YamlNodePtr companion = YamlNode::MakeMap();
                    companion->Set(kQualityCodeKey , std::move(quality));
                    item->Set(kRuntimeCompanionKey, std::move(companion));
                }
                continue;
            }
            item->Set(control.first, YamlNode::MakeScalar(ToStd(control.second->GetValue())));
        }

        if (dataTypeValue == kEnumKey && !enumRefValue.empty())
        {
            item->Set(kEnumRefKey, YamlNode::MakeScalar(enumRefValue));
        }

        if (m_specification.AddCollectionItem(collectionKey, std::move(item)))
        {
            m_contentChanged = true;
            RefreshAll();
            SetStatusText("Added item", 0);
        }
        else
        {
            wxMessageBox("Could not add item: " + ToWx(collectionKey) + " is not a sequence.",
                         kApplicationName, wxOK | wxICON_ERROR, this);
        }
    }

    void MainFrame::OnDelete(wxCommandEvent&)
    {
        wxListCtrl* selectedList = GetSelectedCollectionList();
        const char* collectionKey = GetSelectedCollectionKey();
        if (!selectedList || !collectionKey)
        {
            return;
        }

        const long selectedRow = selectedList->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
        if (selectedRow < 0)
        {
            return;
        }

        if (m_specification.RemoveCollectionItem(collectionKey, static_cast<std::size_t>(selectedRow)))
        {
            m_contentChanged = true;
            RefreshAll();
            SetStatusText(wxString::Format("Deleted item %ld", selectedRow + 1), 0);
        }
    }

    void MainFrame::OnEdit(wxCommandEvent&) 
    {
        wxListCtrl* selectedList = GetSelectedCollectionList();
        const char* collectionKey = GetSelectedCollectionKey();
        const long selectedRow = selectedList
            ? selectedList->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED)
            : -1;
        if (!collectionKey || selectedRow < 0)
        {
            return;
        }

        const std::vector<YamlNodePtr> entries = m_specification.GetCollection(collectionKey);
        if (static_cast<std::size_t>(selectedRow) >= entries.size() || !entries[selectedRow] ||
            !entries[selectedRow]->IsMap())
        {
            return;
        }

        CompleteEntryFromMetaModel(GetSelectedInterfaceType(), entries[selectedRow]);

        struct EditableValue
        {
            YamlNodePtr node;
            wxTextCtrl* control;
        };

        wxString collectionName = m_notebook->GetPageText(m_notebook->GetSelection());
        collectionName = collectionName.BeforeFirst('(').Trim();
        collectionName.Replace(" collection", "");
        collectionName.MakeLower();
        wxDialog dialog(this, wxID_ANY, "Edit " + collectionName + " item",
                wxDefaultPosition, wxDefaultSize,
                wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER);
        wxBoxSizer* sizer = new wxBoxSizer(wxVERTICAL);
        wxFlexGridSizer* fields = new wxFlexGridSizer(2, 6, 8);
        fields->AddGrowableCol(1, 1);
        std::vector<EditableValue> editableValues;
        YamlNodePtr editedSupervision;
        wxTextCtrl* supervisionRequiredControl = nullptr;
        wxTextCtrl* dataTypeControl = nullptr;
        wxTextCtrl* enumRefControl = nullptr;

        const auto addField =
            [&fields, &editableValues, &dialog, &supervisionRequiredControl, &dataTypeControl, &enumRefControl, &entries, selectedRow]
            (const wxString& name, const YamlNodePtr& node, bool readOnly)
        {
            if (!node || !node->IsScalar())
            {
                return;
            }

            fields->Add(new wxStaticText(&dialog, wxID_ANY, name), 0, wxALIGN_CENTER_VERTICAL);

            wxTextCtrl* control = nullptr;
            if (name.CmpNoCase(kDescriptionKey) == 0)
            {
                control = new wxTextCtrl(
                    &dialog,
                    wxID_ANY,
                    ToWx(node->GetScalar()),
                    wxDefaultPosition,
                    wxSize(-1, 100),
                    wxTE_MULTILINE);
            }
            else
            {
                control = new wxTextCtrl(&dialog, wxID_ANY, ToWx(node->GetScalar()));
            }

            if (readOnly)
            {
                control->SetEditable(false);
            }
            fields->Add(control, 1, wxEXPAND);
            if (name == ToWx(kSupervisionRequiredPath))
            {
                supervisionRequiredControl = control;
            }
            if (name == ToWx(FunctionSpecification::kDataTypeKey))
            {
                dataTypeControl = control;
                if (!readOnly)
                {
                    fields->Add(new wxStaticText(&dialog, wxID_ANY, ToWx(kEnumRefKey)), 0,
                                wxALIGN_CENTER_VERTICAL);
                    enumRefControl = new wxTextCtrl(&dialog, wxID_ANY);
                    
                    const YamlNodePtr existingEnumRef = entries[selectedRow]->Find(kEnumRefKey);
                    if (existingEnumRef && existingEnumRef->IsScalar())
                    {
                        enumRefControl->SetValue(ToWx(existingEnumRef->GetScalar()));
                    }
                    
                    fields->Add(enumRefControl, 1, wxEXPAND);

                    const auto updateEnumRefEditable = [dataTypeControl, enumRefControl]()
                    {
                        wxString value = dataTypeControl->GetValue();
                        value = value.Trim();
                        enumRefControl->SetEditable(value == ToWx(kEnumKey) ||
                                                    !enumRefControl->GetValue().empty());
                    };
                    updateEnumRefEditable();
                    dataTypeControl->Bind(wxEVT_TEXT,
                        [updateEnumRefEditable](wxEvent&)
                        {
                            updateEnumRefEditable();
                        });
                }
            }
            if (!readOnly)
            {
                editableValues.push_back({node, control});
            }
        };

        const YamlNodePtr dataType = entries[selectedRow]->Find(FunctionSpecification::kDataTypeKey);
        for (const auto& entry : entries[selectedRow]->GetMap())
        {
            if (entry.first == kEnumRefKey && entry.second && entry.second->IsScalar() &&
                dataType && dataType->IsScalar())
            {
                continue;
            }
            if (entry.first == kRuntimeCompanionKey && entry.second && entry.second->IsMap())
            {
                for (const auto& companion : entry.second->GetMap())
                {
                    if (companion.second && companion.second->IsMap())
                    {
                        for (const auto& field : companion.second->GetMap())
                        {
                            // qualityCode.datatype and qualityCode.enumRef are fixed by the meta model
                            const bool isQualityCodeField = companion.first == kQualityCodeKey;
                            const bool isDisabledField = isQualityCodeField &&
                                (field.first == kDatatypeKey || field.first == kEnumRefKey);
                            addField(ToWx(companion.first + "." + field.first), field.second, isDisabledField);
                        }
                    }
                }
            }
            else if (entry.second && entry.second->IsMap())
            {
                for (const auto& nested : entry.second->GetMap())
                {
                    const std::string fieldPath = entry.first + "." + nested.first;
                    const bool readOnly = collectionKey == FunctionSpecification::kSchedulingKey &&
                        (fieldPath == kExecutionResultTypeFieldPath || fieldPath == kSupervisionRequiredPath);
                    addField(ToWx(fieldPath), nested.second, readOnly);
                }
            }
            else
            {
                addField(ToWx(entry.first), entry.second, false);
            }
        }

        if (editableValues.empty())
        {
            return;
        }

        wxButton* editSupervisionButton = nullptr;
        if (collectionKey == FunctionSpecification::kSchedulingKey)
        {
            editSupervisionButton = new wxButton(&dialog, wxID_ANY, "Edit Supervision");
            editSupervisionButton->Bind(wxEVT_BUTTON,
                [&dialog, &entries, selectedRow, &editedSupervision, supervisionRequiredControl]
                (wxCommandEvent&)
                {
                    const YamlNodePtr existingSupervision = editedSupervision
                        ? editedSupervision
                        : entries[selectedRow]->Find(kSupervisionKey);
                    wxDialog supervisionDialog(&dialog, wxID_ANY, "Edit Supervision",
                                               wxDefaultPosition, wxDefaultSize,
                                               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER);
                    wxBoxSizer* supervisionSizer = new wxBoxSizer(wxVERTICAL);
                    SupervisionEditor editor(supervisionDialog, *supervisionSizer,
                                             existingSupervision);
                    supervisionSizer->Add(
                        supervisionDialog.CreateSeparatedButtonSizer(wxOK | wxCANCEL),
                        0, wxEXPAND | wxALL, 8);
                    supervisionDialog.SetSizerAndFit(supervisionSizer);
                    supervisionDialog.SetMinSize(wxSize(500, -1));
                    supervisionDialog.CentreOnParent();
                    if (supervisionDialog.ShowModal() == wxID_OK)
                    {
                        editedSupervision = editor.Build();
                        if (supervisionRequiredControl)
                        {
                            supervisionRequiredControl->SetValue(
                                ToWx(editedSupervision->ScalarOf(kSupervisionRequiredKey)));
                        }
                        dialog.Layout();
                        dialog.Fit();
                    }
                });
        }

        sizer->Add(fields, 1, wxEXPAND | wxALL, 12);
        if (editSupervisionButton)
        {
            wxBoxSizer* actionSizer = new wxBoxSizer(wxHORIZONTAL);
            actionSizer->Add(editSupervisionButton, 0, wxALIGN_CENTER_VERTICAL);
            actionSizer->AddStretchSpacer();
            actionSizer->Add(dialog.CreateStdDialogButtonSizer(wxOK | wxCANCEL),
                             0, wxALIGN_CENTER_VERTICAL);
            sizer->Add(actionSizer, 0, wxEXPAND | wxALL, 8);
        }
        else
        {
            sizer->Add(dialog.CreateSeparatedButtonSizer(wxOK | wxCANCEL),
                       0, wxEXPAND | wxALL, 8);
        }
        dialog.SetSizerAndFit(sizer);
        dialog.SetMinSize(wxSize(450, -1));
        dialog.CentreOnParent();
        if (dialog.ShowModal() != wxID_OK)
        {
            return;
        }

        m_contentChanged = true;        
        for (const EditableValue& value : editableValues)
        {
            value.node->SetScalar(ToStd(value.control->GetValue()));
        }

        if (dataTypeControl && enumRefControl)
        {
            const std::string enumRefValue = ToStd(enumRefControl->GetValue());
            const YamlNodePtr existingEnumRef = entries[selectedRow]->Find(kEnumRefKey);
            if (existingEnumRef && existingEnumRef->IsScalar())
            {
                existingEnumRef->SetScalar(enumRefValue);
            }
            else if (!enumRefValue.empty())
            {
                entries[selectedRow]->Set(kEnumRefKey, YamlNode::MakeScalar(enumRefValue));
            }
        }

        if (editedSupervision)
        {
            entries[selectedRow]->Set(kSupervisionKey, std::move(editedSupervision));
        }
        RefreshAll();
        SetStatusText(wxString::Format("Edited item %ld", selectedRow + 1), 0);
    }

    void MainFrame::OnValidation(wxCommandEvent&)
    {
        if (!m_specification.IsLoaded())
        {
            return;
        }

        // Two independent checks of the same content:
        //  - C++ syntax check (validate_function.cpp, rules from the meta model file)
        //  - Python validation (validate_afs.py), the counterpart of the syntax check
        const std::string content = m_specification.ToText();
        ValidateFunction validateFunction;

        std::string cppError;
        const bool cppOk = validateFunction.SyntaxCheckIsOK(m_metaModel, content, cppError);

        if (!cppOk)
        {
            wxMessageBox("Syntax check FAILED:\n\n" + ToWx(cppError),
                         kApplicationName, wxOK | wxICON_ERROR, this);
            return;
        }

        ValidateFunction::PythonRunner runner;
        if (IsPythonToolingAvailable())
        {
            runner = [](const std::string& afsPath, std::vector<std::string>& output)
            {
                wxArrayString out, err;
                const long rc = RunPythonScript("validate_afs.py",
                                                wxString::Format("\"%s\"", ToWx(afsPath)), out, err);
                for (const auto& line : out)
                {
                    output.push_back(ToStd(line));
                }
                for (const auto& line : err)
                {
                    output.push_back(ToStd(line));
                }
                return static_cast<int>(rc);
            };
        }
        std::string pythonError;
        const bool validationOk = validateFunction.PythonCheckIsOK(content, runner, pythonError);

        if (!validationOk)
        {
            wxString message = "Validation FAILED:\n\n" + ToWx(pythonError);
            if (!runner)
            {
                message += "\n\n" + GetPythonUnavailableMessage();
            }
            wxMessageBox(message, kApplicationName, wxOK | wxICON_ERROR, this);
            return;
        }

        wxMessageBox("All checks passed (syntax check and validation).",
                     kApplicationName, wxOK | wxICON_INFORMATION, this);
    }

    bool MainFrame::SyntaxCheckIsOK(bool doNotShowOnSuccess, const std::string& contextMessage)
    {
        if (!m_specification.IsLoaded())
        {
            return false;
        }

        std::string error;
        ValidateFunction validateFunction;
        if (validateFunction.SyntaxCheckIsOK(m_metaModel, m_specification.ToText(), error))
        {
            if (!doNotShowOnSuccess)
            {
                wxMessageBox(contextMessage + "No syntax errors found.",
                            kApplicationName,
                            wxOK | wxICON_INFORMATION, this);
            }
            return true;
        }
        else
        {
            wxMessageBox(contextMessage + "Syntax error found:\n\n" + ToWx(error),
                        kApplicationName,
                        wxOK | wxICON_ERROR, this);
        }  
        return false;
    }

    void MainFrame::OnShow(wxCommandEvent&)
    {
        if (!m_specification.IsLoaded())
        {
            return;
        }

        wxDialog dialog(this, wxID_ANY, "Function specification", wxDefaultPosition,
                        wxSize(900, 650), wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER);
        wxBoxSizer* sizer = new wxBoxSizer(wxVERTICAL);
        sizer->Add(new wxTextCtrl(&dialog, wxID_ANY, ToWx(m_specification.ToText()),
                                wxDefaultPosition, wxDefaultSize,
                                wxTE_MULTILINE | wxTE_READONLY | wxTE_DONTWRAP),
                   1, wxEXPAND | wxALL, 8);
        wxBoxSizer* buttonSizer = new wxBoxSizer(wxHORIZONTAL);
        wxButton* syntaxCheckButton = new wxButton(&dialog, wxID_ANY, "Syntax check");
        syntaxCheckButton->Bind(wxEVT_BUTTON, &MainFrame::OnValidation, this);
        buttonSizer->Add(syntaxCheckButton);
        buttonSizer->AddStretchSpacer();
        buttonSizer->Add(dialog.CreateButtonSizer(wxOK));
        sizer->Add(buttonSizer, 0, wxEXPAND | wxALL, 8);
        dialog.SetSizer(sizer);
        dialog.CentreOnParent();
        dialog.ShowModal();
    }

    bool MainFrame::SelectCreateApiLanguage(wxString& selectedLanguage, wxString& languageArg)
    {
        wxArrayString languages;
        for (const char* language : kCreateApiLanguages)
        {
            languages.Add(language);
        }

        wxConfigBase* config = wxConfigBase::Get();
        selectedLanguage.clear();
        config->Read(kCreateApiDefaultLanguageConfigKey, &selectedLanguage);
        if (!selectedLanguage.IsEmpty() && languages.Index(selectedLanguage) == wxNOT_FOUND)
        {
            wxMessageBox("The configured default API language is invalid. "
                         "Please update it in Settings.",
                         kApplicationName, wxOK | wxICON_ERROR, this);
            return false;
        }

        if (selectedLanguage.IsEmpty())
        {
            wxSingleChoiceDialog langDialog(this, "Select target language for adapter generation:",
                                            "Create API", languages);

            wxString lastLanguage;
            config->Read(kCreateApiLanguageConfigKey, &lastLanguage);
            const int lastIndex = languages.Index(lastLanguage);
            if (lastIndex != wxNOT_FOUND)
            {
                langDialog.SetSelection(lastIndex);
            }

            if (langDialog.ShowModal() != wxID_OK)
            {
                return false;
            }

            selectedLanguage = langDialog.GetStringSelection();
            config->Write(kCreateApiLanguageConfigKey, selectedLanguage);
            config->Flush();
        }

        if (selectedLanguage == "C")         languageArg = "c";
        else if (selectedLanguage == "Rust") languageArg = "rust";
        else                                 languageArg = "cpp";
        return true;
    }

    void MainFrame::OnCreateAPI(wxCommandEvent& event)
    {
        if (!m_specification.IsLoaded())
        {
            return;
        }

        if (!IsPythonToolingAvailable())
        {
            wxMessageBox(GetPythonUnavailableMessage(),
                         kApplicationName, wxOK | wxICON_WARNING, this);
            return;
        }

        const wxString afsPath = ToWx(m_specification.GetSourcePath());
        if (afsPath.IsEmpty())
        {
            wxMessageBox("Save the .afs file before generating an adapter.\n\n"
                         "The generator needs a saved file on disk.",
                         kApplicationName, wxOK | wxICON_WARNING, this);
            return;
        }

        // The generator reads the .afs file from disk: unsaved changes would be missing
        if (m_contentChanged)
        {
            const wxString changes = DescribeUnsavedChanges();
            wxMessageDialog unsavedDialog(this,
                "The function specification has unsaved changes.\n\n" +
                (changes.IsEmpty() ? wxString() : changes + "\n") +
                "The Function API and the related source files are generated from the last "
                "saved version and would be inconsistent with the current specification.\n\n"
                "Save the specification and create the API?",
                "Unsaved changes detected", wxOK | wxCANCEL | wxCANCEL_DEFAULT | wxICON_WARNING);
            unsavedDialog.SetOKCancelLabels("Save and Create API", "Cancel");
            if (unsavedDialog.ShowModal() != wxID_OK)
            {
                return;
            }
            OnSaveSpecification(event);
            if (m_contentChanged)
            {
                return;   // not saved (syntax check failed, write error or Save as cancelled)
            }
        }

        wxString selectedLanguage;
        wxString languageArg;
        if (!SelectCreateApiLanguage(selectedLanguage, languageArg))
        {
            return;
        }

        // --- Output directory (configured in Settings) ---
        // Not configured: the generator decides, its default is the "generated" folder of the
        // function_designer project. It creates <output>/<language>/<function>/api/<function>_api.h
        // and <output>/<language>/common/autoapiframework_enums.h below it.
        wxString outputDir;
        wxConfigBase::Get()->Read(kCreateApiOutputDirConfigKey, &outputDir);
        wxString outputArg;
        if (!outputDir.IsEmpty())
        {
            if (!wxFileName::DirExists(outputDir))
            {
                wxMessageBox("Configured output directory does not exists.\n\n" +  outputDir + "\n\nUse default output directory instead.",
                         kApplicationName, wxOK | wxICON_INFORMATION, this);
            }  
            else          
            {
                outputArg = wxString::Format(" --output-dir \"%s\"", outputDir);
            }   
        }

        // --- Shared enums ---
        // Always <output>/<language>/common (no --enums-dir): every language has its own enums
        // file, and the C and C++ files have the same name, so they must not share one folder.
        // The enums file is created if it is missing and left untouched when it already exists
        // for the current meta model version.

        // --- Generated parts ---
        // C++: Function API (Code Generator 1) plus the Function Adapter and Middleware
        // Abstraction skeletons (step 1, placeholders). C and Rust: API only.
        const wxString partsArg = (languageArg == "cpp") ? " --parts api,adapter,middleware" : "";

        wxArrayString output, errors;
        const long rc = RunPythonScript(
            "generate_adapter.py",
            wxString::Format("\"%s\" --language %s%s%s",
                             afsPath, languageArg, outputArg, partsArg),
            output, errors);

        wxString result;
        for (const auto& line : output) { result += line + "\n"; }
        for (const auto& line : errors) { result += line + "\n"; }

        if (rc == 0)
        {
            wxMessageBox(wxString(languageArg == "cpp"
                                      ? "Function API, Function Adapter skeleton and Middleware Abstraction skeleton"
                                      : "Function API") +
                         " generated successfully (" + selectedLanguage + ").\n\n" + result +
                         "\n(The generated code folder can be changed in Settings. "
                         "Default: the \"generated\" folder of the function_designer project.)",
                         kApplicationName, wxOK | wxICON_INFORMATION, this);
        }
        else
        {
            wxMessageBox("Function API generation FAILED.\n\n" + result,
                         kApplicationName, wxOK | wxICON_ERROR, this);
        }
    }

    void MainFrame::OnAbout(wxCommandEvent&) 
    {
        wxDialog dialog(this, wxID_ANY, "About " + wxString(kApplicationName), wxDefaultPosition,
                        wxDefaultSize, wxDEFAULT_DIALOG_STYLE);
        wxBoxSizer* sizer = new wxBoxSizer(wxVERTICAL);

        wxImage logoImage(FindRuntimeFile(kLogoFileNameLarge), wxBITMAP_TYPE_PNG);
        if (logoImage.IsOk())
        {
            sizer->Add(new wxStaticBitmap(&dialog, wxID_ANY, wxBitmap(logoImage)), 0,
                       wxALIGN_CENTER_HORIZONTAL | wxALL, 12);
        }
        sizer->Add(new wxStaticText(&dialog, wxID_ANY, wxString(kApplicationName)
                    + " - " + wxString(kApplicationVersion) + "\n\n"
                    "Reads, displays and writes Eclipse autoapiframework function\n"
                    "specifications (*.afs, YAML content) based on the framework meta model.",
                    wxDefaultPosition, wxDefaultSize, wxALIGN_CENTER_HORIZONTAL),
                   0, wxALIGN_CENTER_HORIZONTAL | wxLEFT | wxRIGHT | wxBOTTOM, 12);
        sizer->Add(dialog.CreateSeparatedButtonSizer(wxOK), 0, wxEXPAND | wxALL, 8);
        dialog.SetSizerAndFit(sizer);
        dialog.CentreOnParent();
        dialog.ShowModal();
    }

    void MainFrame::OnGetVssToolVersion(wxCommandEvent&)
    {
        auto version = GetVssToolsVersion();
        wxMessageBox("Recommended vss-tools version: 6.1\n\nFound: " + version,
                    kApplicationName,
                    wxOK | wxICON_INFORMATION, this);
    }

    void MainFrame::OnQuickTips(wxCommandEvent&)
    {
        std::string title = "Quick Tips:\n";
        wxMessageBox( title + "\nThe automatic syntax check performed before saving a file to disk can be disabled.\n" +
                     "\nAdd 'null' to mandatory properties so that they are accepted by the syntax check.\n"
                     "\nThe function name must not contain the character '-'. Use CamelCase instead, e.g. SpeedHazardDetection.\n"
                     "\nThe supervision node on the Scheduling collection is editable in the 'Edit scheduling item' dialog.\n" +
                     "\nExisting *.afs files can be opened by dragging and dropping them onto the application window.\n",
                     kApplicationName,
                     wxOK | wxICON_INFORMATION, this);
    } 

    void MainFrame::OnHelp(wxCommandEvent&) { wxLaunchDefaultBrowser(kHelpUrl); }

    void MainFrame::OnExit(wxCommandEvent&) { Close(); }

    void MainFrame::OnClose(wxCloseEvent& event)
    {
        if (event.CanVeto() && m_contentChanged &&
            wxMessageBox("The current function specification has unsaved changes.\n\n"
                         "Discard changes and close the application?",
                         kApplicationName, wxYES_NO | wxNO_DEFAULT | wxICON_WARNING, this) != wxYES)
        {
            event.Veto();
            return;
        }
        event.Skip();
    }

    void MainFrame::LoadSpecification(const wxString& path) 
    {
        if (m_contentChanged &&
            wxMessageBox("The current function specification has unsaved changes.\n\n"
                         "Discard changes and open another file?",
                         kApplicationName, wxYES_NO | wxNO_DEFAULT | wxICON_WARNING, this) != wxYES)
        {
            return;
        }

        std::string error;
        FunctionSpecification specification;
        if (!specification.Load(m_metaModel.GetVersion(), ToStd(path), error)) 
        {
            wxMessageBox("Could not read function specification:\n\n" + ToWx(error),
                        kApplicationName, wxOK | wxICON_ERROR, this);
            return;
        }
        m_contentChanged = false;
        m_specification = std::move(specification);
        RememberSavedState();
        AddRecentFile(path);
        m_newButton->Enable(false);
        GetMenuBar()->Enable(ID_NewSpecification, false);
        m_saveButton->Enable(m_saveButton);
        m_saveAsButton->Enable(true);
        GetMenuBar()->Enable(ID_SaveSpecification, m_contentChanged);	        
        GetMenuBar()->Enable(ID_SaveSpecificationAs, true);				
        m_showButton->Enable(true);
        GetMenuBar()->Enable(ID_ShowMetaModel, true);				
        m_validationButton->Enable(true);        
		m_createAPIButton->Enable(true);
        RefreshAll();
        UpdateTitleAndStatus();
    }

    void MainFrame::AddRecentFile(const wxString& path)
    {
        wxConfigBase* config = wxConfigBase::Get();
        long count = 0;
        config->Read(wxString(kRecentFilesConfigKey) + "/Count", &count, 0);

        const wxString fullPath = wxFileName(path).GetFullPath();
        wxArrayString recentFiles;
        recentFiles.Add(fullPath);
        for (long index = 0; index < count && index < kMaxRecentFiles; ++index)
        {
            wxString recentPath;
            config->Read(wxString(kRecentFilesConfigKey) + "/" + wxString::Format("%ld", index),
                         &recentPath);
            if (!recentPath.empty() && recentPath != fullPath &&
                recentFiles.size() < static_cast<unsigned int>(kMaxRecentFiles))
            {
                recentFiles.Add(recentPath);
            }
        }

        config->Write(wxString(kRecentFilesConfigKey) + "/Count",
                      static_cast<long>(recentFiles.size()));
        for (std::size_t index = 0; index < recentFiles.size(); ++index)
        {
            config->Write(wxString(kRecentFilesConfigKey) + "/" +
                          wxString::Format("%lu", static_cast<unsigned long>(index)),
                          recentFiles[index]);
        }
        config->Flush();
        RefreshRecentFiles();
    }

    void MainFrame::RefreshRecentFiles()
    {
        for (int id = ID_RecentFiles; id <= ID_RecentFilesLast; ++id)
        {
            if (m_recentFilesMenu->FindItem(id))
            {
                m_recentFilesMenu->Delete(id);
            }
        }
        if (m_recentFilesMenu->FindItem(ID_NoRecentFiles))
        {
            m_recentFilesMenu->Delete(ID_NoRecentFiles);
        }
        wxConfigBase* config = wxConfigBase::Get();
        long count = 0;
        config->Read(wxString(kRecentFilesConfigKey) + "/Count", &count, 0);
        count = std::max(0L, std::min(count, static_cast<long>(kMaxRecentFiles)));

        int itemCount = 0;
        for (long index = 0; index < count; ++index)
        {
            wxString path;
            if (config->Read(wxString(kRecentFilesConfigKey) + "/" +
                             wxString::Format("%ld", index), &path) && !path.empty())
            {
                m_recentFilesMenu->Append(ID_RecentFiles + static_cast<int>(index), path);
                ++itemCount;
            }
        }

        if (itemCount == 0)
        {
            wxMenuItem* emptyItem = m_recentFilesMenu->Append(ID_NoRecentFiles, "No recent files");
            emptyItem->Enable(false);
        }
    }

    bool MainFrame::LoadMetaModel(const wxString& path, bool reportErrors) 
    {
        std::string error;
        if (!m_metaModel.Load(ToStd(path), error)) 
        {
            if (reportErrors) 
            {
                wxMessageBox("Could not read meta model:\n\n" + ToWx(error), kApplicationName,
                            wxOK | wxICON_ERROR, this);
            }
            return false;
        }
        m_metaModelLabel->SetLabel("Meta model: " + ToWx(m_metaModel.GetName()) + " " +
                                ToWx(m_metaModel.GetVersion()));
        m_metaModelLabel->GetParent()->Layout();
        return true;
    }

    void MainFrame::RefreshAll() 
    {
        UpdateSaveButtonState();
        m_editEnumsButton->Enable(m_specification.IsLoaded());
        FillAttributes();
        FillCollection(m_signalList, FunctionSpecification::kDataInterfacesKey, kDataInterfaceTypeKey);
        FillCollection(m_parameterList, FunctionSpecification::kParametersKey, kParameterInterfaceTypeKey);
        FillCollection(m_schedulingList, FunctionSpecification::kSchedulingKey, kSchedulingInterfaceTypeKey);
        FillCollection(m_errorList, FunctionSpecification::kErrorsKey, kErrorInterfaceTypeKey);

        m_notebook->SetPageText(1, wxString::Format(
            "Signal collection (%d)",
            static_cast<int>(m_specification.GetCollection(FunctionSpecification::kDataInterfacesKey).size())));
        m_notebook->SetPageText(2, wxString::Format(
            "Parameter collection (%d)",
            static_cast<int>(m_specification.GetCollection(FunctionSpecification::kParametersKey).size())));
        m_notebook->SetPageText(3, wxString::Format(
            "Scheduling collection (%d)",
            static_cast<int>(m_specification.GetCollection(FunctionSpecification::kSchedulingKey).size())));
        m_notebook->SetPageText(4, wxString::Format(
            "Error collection (%d)",
            static_cast<int>(m_specification.GetCollection(FunctionSpecification::kErrorsKey).size())));
        UpdateCollectionButtonStates();
        UpdateChangeHighlights();
    }

    void MainFrame::UpdateSaveButtonState()
    {
        GetMenuBar()->Enable(ID_SaveSpecification, m_contentChanged);
        m_saveButton->Enable(m_contentChanged);
        UpdateChangeHighlights();
    }

    void MainFrame::RememberSavedState()
    {
        m_savedEntries.clear();
        for (const std::string& key : ComparedCollections())
        {
            std::vector<std::string>& signatures = m_savedEntries[key];
            for (const YamlNodePtr& entry : m_specification.GetCollection(key))
            {
                signatures.push_back(NodeSignature(entry));
            }
        }
        m_savedName = m_specification.GetName();
        m_savedVersion = m_specification.GetVersion();
        m_savedDescription = m_specification.GetDescription();
        UpdateChangeHighlights();
    }

    void MainFrame::UpdateChangeHighlights()
    {
        const std::pair<wxListCtrl*, const char*> lists[] = {
            {m_signalList, FunctionSpecification::kDataInterfacesKey},
            {m_parameterList, FunctionSpecification::kParametersKey},
            {m_schedulingList, FunctionSpecification::kSchedulingKey},
            {m_errorList, FunctionSpecification::kErrorsKey}};

        for (const auto& list : lists)
        {
            if (!list.first)
            {
                continue;
            }
            const auto saved = m_savedEntries.find(list.second);
            std::size_t removed = 0;
            const std::vector<bool> changed = ChangedEntries(
                m_specification.GetCollection(list.second),
                saved != m_savedEntries.end() ? saved->second : std::vector<std::string>(), removed);

            const long rows = std::min(static_cast<long>(list.first->GetItemCount()),
                                       static_cast<long>(changed.size()));
            for (long row = 0; row < rows; ++row)
            {
                list.first->SetItemBackgroundColour(
                    row, changed[static_cast<std::size_t>(row)] ? ChangedColour()
                                                                : list.first->GetBackgroundColour());
            }
        }

        const auto highlightField = [this](wxTextCtrl* control, const std::string& saved,
                                           const std::string& current)
        {
            if (!control)
            {
                return;
            }
            const bool changed = m_specification.IsLoaded() && saved != current;
            control->SetBackgroundColour(changed ? ChangedColour()
                                                 : wxSystemSettings::GetColour(wxSYS_COLOUR_WINDOW));
            control->Refresh();
        };
        highlightField(m_nameText, m_savedName, m_specification.GetName());
        highlightField(m_versionText, m_savedVersion, m_specification.GetVersion());
        highlightField(m_descriptionText, m_savedDescription, m_specification.GetDescription());
    }

    wxString MainFrame::DescribeUnsavedChanges() const
    {
        std::size_t changedEntries = 0;
        std::size_t removedEntries = 0;
        for (const std::string& key : ComparedCollections())
        {
            const auto saved = m_savedEntries.find(key);
            std::size_t removed = 0;
            const std::vector<bool> changed = ChangedEntries(
                m_specification.GetCollection(key),
                saved != m_savedEntries.end() ? saved->second : std::vector<std::string>(), removed);
            changedEntries += static_cast<std::size_t>(std::count(changed.begin(), changed.end(), true));
            removedEntries += removed;
        }
        const bool headerChanged = m_savedName != m_specification.GetName() ||
                                   m_savedVersion != m_specification.GetVersion() ||
                                   m_savedDescription != m_specification.GetDescription();

        wxString text;
        if (changedEntries > 0)
        {
            text += wxString::Format("Changed or new entries: %lu (highlighted in the tables)\n",
                                     static_cast<unsigned long>(changedEntries));
        }
        if (removedEntries > 0)
        {
            text += wxString::Format("Removed entries: %lu\n", static_cast<unsigned long>(removedEntries));
        }
        if (headerChanged)
        {
            text += "Name, version or description changed (highlighted)\n";
        }
        return text;
    }

    void MainFrame::FillAttributes() 
    {
        m_attributeList->DeleteAllItems();
        long row = 0;
        for (const auto& attribute : m_specification.GetAttributes()) 
        {
            if (attribute.first == kNameKey || attribute.first == kVersionKey  ||
                attribute.first == kDescriptionKey)
            {
                continue;
            }
            m_attributeList->InsertItem(row, ToWx(attribute.first));
            m_attributeList->SetItem(row, 1, OneLine(attribute.second));
            ++row;
        }
        m_nameText->ChangeValue(ToWx(m_specification.GetName()));
        m_versionText->ChangeValue(ToWx(m_specification.GetVersion()));
        m_descriptionText->ChangeValue(ToWx(m_specification.GetDescription()));
    }

    void MainFrame::FillCollection(wxListCtrl* list, const std::string& collectionKey,
                                const std::string& interfaceTypeName) 
    {
        const std::vector<YamlNodePtr> entries = m_specification.GetCollection(collectionKey);
        const std::vector<std::string> columns = m_metaModel.ColumnsFor(interfaceTypeName, entries);

        list->ClearAll();
        list->AppendColumn("#", wxLIST_FORMAT_RIGHT, kFirstColumnWidth);
        for (const std::string& column : columns) 
        {
            list->AppendColumn(ToWx(column), wxLIST_FORMAT_LEFT, kMinColumnWidth);
        }

        long row = 0;
        for (const YamlNodePtr& entry : entries) 
        {
            list->InsertItem(row, wxString::Format("%ld", row + 1));
            for (std::size_t column = 0; column < columns.size(); ++column) 
            {
                list->SetItem(row, static_cast<int>(column) + 1, CellValue(entry, columns[column]));
            }
            ++row;
        }
        AutoSizeColumns(list);
    }

    wxListCtrl* MainFrame::GetSelectedCollectionList() const
    {
        switch (m_notebook->GetSelection())
        {
        case 1:
            return m_signalList;
        case 2:
            return m_parameterList;
        case 3:
            return m_schedulingList;
        case 4:
            return m_errorList;
        default:
            return nullptr;
        }
    }

    const char* MainFrame::GetSelectedCollectionKey() const
    {
        switch (m_notebook->GetSelection())
        {
        case 1:
            return FunctionSpecification::kDataInterfacesKey;
        case 2:
            return FunctionSpecification::kParametersKey;
        case 3:
            return FunctionSpecification::kSchedulingKey;
        case 4:
            return FunctionSpecification::kErrorsKey;
        default:
            return nullptr;
        }
    }

    std::string MainFrame::GetSelectedInterfaceType() const
    {
        switch (m_notebook->GetSelection())
        {
        case 1:
            return kDataInterfaceTypeKey;
        case 2:
            return kParameterInterfaceTypeKey;
        case 3:
            return kSchedulingInterfaceTypeKey;
        case 4:
            return kErrorInterfaceTypeKey;
        default:
            return std::string();
        }
    }

    void MainFrame::CompleteEntryFromMetaModel(const std::string& interfaceType,
                                               const YamlNodePtr& entry) const
    {
        if (interfaceType.empty() || !entry || !entry->IsMap())
        {
            return;
        }

        for (const std::string& field : m_metaModel.ColumnsFor(interfaceType, {}))
        {
            if (interfaceType == kSchedulingInterfaceTypeKey && field == kExecutionResultKey)
            {
                YamlNodePtr result = entry->Find(field);
                if (!result || !result->IsMap())
                {
                    result = YamlNode::MakeMap();
                    entry->Set(field, result);
                }
                if (!result->Find(kExecutionResultTypeKey))
                {
                    std::string enumReference;
                    if (const YamlNodePtr* type = m_metaModel.FindInterfaceType(interfaceType))
                    {
                        const YamlNodePtr properties = (*type)->Find(kPropertiesKey);
                        const YamlNodePtr definition = properties ? properties->Find(field) : nullptr;
                        if (definition)
                        {
                            enumReference = definition->ScalarOf(kEnumRefKey);
                        }
                    }
                    result->Set(kExecutionResultTypeKey, YamlNode::MakeScalar(enumReference));
                }
                continue;
            }

            if (interfaceType == kSchedulingInterfaceTypeKey && field == kSupervisionKey)
            {
                YamlNodePtr supervision = entry->Find(field);
                if (!supervision || !supervision->IsMap())
                {
                    supervision = YamlNode::MakeMap();
                    entry->Set(field, supervision);
                }
                if (!supervision->Find(kSupervisionRequiredKey))
                {
                    supervision->Set(kSupervisionRequiredKey, YamlNode::MakeScalar("false"));
                }
                continue;
            }

            if (interfaceType == kDataInterfaceTypeKey && field == kQualityCodeKey)
            {
                YamlNodePtr companion = entry->Find(kRuntimeCompanionKey);
                if (!companion || !companion->IsMap())
                {
                    companion = YamlNode::MakeMap();
                    entry->Set(kRuntimeCompanionKey, companion);
                }
                YamlNodePtr quality = companion->Find(kQualityCodeKey);
                if (!quality || !quality->IsMap())
                {
                    quality = YamlNode::MakeMap();
                    quality->Set(kNameKey, YamlNode::MakeScalar(""));
                    quality->Set(kDatatypeKey, YamlNode::MakeScalar(kEnumKey));
                    quality->Set(kEnumRefKey, YamlNode::MakeScalar(kDataQualityKey));
                    companion->Set(kQualityCodeKey, quality);
                }
                continue;
            }

            if (!entry->Find(field))
            {
                entry->Set(field, YamlNode::MakeScalar(""));
            }
        }
    }

    void MainFrame::UpdateCollectionButtonStates()
    {
        wxListCtrl* selectedList = GetSelectedCollectionList();
        const bool hasSelectedItem = selectedList && selectedList->GetSelectedItemCount() > 0;
        m_addWithVspecFileButton->Enable((m_notebook->GetSelection() == 1) || (m_notebook->GetSelection() == 2));
        m_addButton->Enable(selectedList != nullptr);
        m_deleteButton->Enable(hasSelectedItem);
        m_editButton->Enable(hasSelectedItem);
    }

    void MainFrame::UpdateMetaModelButtonStates()
    {
        const bool metaModelLoaded = m_metaModel.IsLoaded();
        const bool specificationLoaded = m_specification.IsLoaded();     
        m_newButton->Enable(metaModelLoaded && !specificationLoaded);
        GetMenuBar()->Enable(ID_NewSpecification, metaModelLoaded && !specificationLoaded);		
        m_readButton->Enable(metaModelLoaded);
        GetMenuBar()->Enable(ID_OpenSpecification, metaModelLoaded);				
        m_metaButton->Enable(!metaModelLoaded);
        m_showMetaModelButton->Enable(metaModelLoaded);
        GetMenuBar()->Enable(ID_ShowMetaModel, metaModelLoaded);

    }

    void MainFrame::UpdateTitleAndStatus() 
    {
        if (!m_specification.IsLoaded()) 
        {
            SetTitle(kApplicationName);
            SetStatusText("No function specification loaded", 0);
            SetStatusText(m_metaModel.IsLoaded() ? "Meta model loaded" : "No meta model", 1);
            return;
        }
        SetTitle(wxString(kApplicationName) + " - " + ToWx(m_specification.GetName()) + " [" +
                wxFileName(ToWx(m_specification.GetSourcePath())).GetFullName() + "]");
        SetStatusText("Read: " + ToWx(m_specification.GetSourcePath()), 0);
        SetStatusText("Meta model reference: " + ToWx(m_specification.GetMetaModelName()) + " " +
                        ToWx(m_specification.GetMetaModelVersion()),
                    1);
    }

    std::string MainFrame::GetGitTagAndVersion(const std::string& prefix, const wxString& repoDir)
    {
        std::string version = "";
        wxString gitVersion = GetGitVersion(repoDir);
        wxString gitTag = GetGitTag(repoDir);
        if(!gitTag.empty() && !gitVersion.empty() && gitTag != "Unknown" && gitVersion != "Unknown")
        {
            version = prefix + gitTag + " (Commit " + gitVersion + ")";
        }
        return version;
    }

    wxString MainFrame::GetGitVersion(const wxString& repoDir)
    {
        wxArrayString output, errors;
        wxString cmd = wxString::Format("git -C \"%s\" describe --tags", repoDir);

        long rc = wxExecute(cmd, output, errors, wxEXEC_SYNC);
        if (rc != 0 || output.IsEmpty())
        {
            return "Unknown";
        }

        return output[0];
    }

    wxString MainFrame::GetGitTag(const wxString& repoDir)
    {
        wxArrayString output, errors;
        wxString cmd = wxString::Format("git -C \"%s\" describe --tags --abbrev=0", repoDir);

        long rc = wxExecute(cmd, output, errors, wxEXEC_SYNC);
        if (rc != 0 || output.IsEmpty())
        {
            return "Unknown";
        }

        return output[0];
    }

    wxString MainFrame::GetVspecExecutable()
    {
        return wxString::FromUTF8(AFD_VSPEC_EXECUTABLE);
    }

    bool MainFrame::IsVspecAvailable()
    {
        const wxString executable = GetVspecExecutable();
        return !executable.IsEmpty() && wxFileName::FileExists(executable);
    }

    wxString MainFrame::GetVspecUnavailableMessage()
    {
        const wxString executable = GetVspecExecutable();
        if (executable.IsEmpty())
        {
            return "vss-tools was not installed when this application was built, "
                   "so vspec files cannot be imported.\n\n"
                   "Install vss-tools and re-run CMake to enable this feature.";
        }

        return "vss-tools is not installed on this machine, so vspec files cannot be imported.\n\n"
               "The vspec executable configured at build time is not present:\n" + executable +
               "\n\nInstall vss-tools at that location, or rebuild the application on this machine.";
    }

    wxString MainFrame::RunVspec2Json(const wxString& vspecFile, const wxString& outputFile)
    {
        wxArrayString output, errors;
        const wxString executable = GetVspecExecutable();
        if (!IsVspecAvailable())
        {
            return "ERROR: " + GetVspecUnavailableMessage();
        }

        wxString cmd = wxString::Format(
            "\"%s\" export json --vspec \"%s\" --output \"%s\"",
            executable,
            vspecFile,
            outputFile);

        long rc = wxExecute(cmd, output, errors, wxEXEC_SYNC);
        if (rc != 0)
        {
            wxString err;
            for (const auto& e : errors)
            {
                err += e + "\n";
            }

            return err.empty()
                ? wxString::Format("ERROR: VSPEC conversion failed with exit code %ld.", rc)
                : "ERROR: " + err;
        }

        return outputFile;
    }

    // -------------------------------------------------------------------------
    // Tooling helpers (validation and code generation)
    //
    // The GUI uses the stand-alone executables built next to it
    // (AutoAPIFunctionDesigner_ValidateAFS, AutoAPIFunctionDesigner_CodeGen_1), so no Python
    // installation with extra packages is needed. If they are missing, it falls back to
    // running the scripts from tools/ with the Python found at build time.
    // -------------------------------------------------------------------------

    namespace
    {
        // Maps a tools/ script to the stand-alone executable built from it.
        // Returns the full path, or an empty string if the executable is not next to the application.
        wxString ToolExecutableFor(const wxString& script)
        {
            const char* exeName = nullptr;
            if (script == "validate_afs.py")         exeName = "AutoAPIFunctionDesigner_ValidateAFS";
            else if (script == "generate_adapter.py") exeName = "AutoAPIFunctionDesigner_CodeGen_1";
            if (exeName == nullptr)
            {
                return wxString();
            }
#ifdef _WIN32
            const wxString suffix = ".exe";
#else
            const wxString suffix;
#endif
            const wxFileName self(wxStandardPaths::Get().GetExecutablePath());
            const wxFileName tool(self.GetPath(), wxString::FromUTF8(exeName) + suffix);
            return tool.FileExists() ? tool.GetFullPath() : wxString();
        }

        wxString ToolsDirectory()
        {
            const wxFileName self(wxStandardPaths::Get().GetExecutablePath());
            return wxFileName(self.GetPath(), "tools").GetFullPath();
        }
    }

    wxString MainFrame::GetPythonExecutable()
    {
        return wxString::FromUTF8(AFD_PYTHON_EXECUTABLE);
    }

    bool MainFrame::IsPythonToolingAvailable()
    {
        // Preferred: the stand-alone executables next to the application.
        if (!ToolExecutableFor("validate_afs.py").IsEmpty() &&
            !ToolExecutableFor("generate_adapter.py").IsEmpty())
        {
            return true;
        }

        // Fallback: Python plus the scripts copied to tools/.
        const wxString python = GetPythonExecutable();
        if (python.IsEmpty() || !wxFileName::FileExists(python))
        {
            return false;
        }
        // Check that the tools/ directory with the scripts was copied next to the executable
        const wxString toolsDir = ToolsDirectory();
        return wxFileName::DirExists(toolsDir) &&
               wxFileName::FileExists(wxFileName(toolsDir, "validate_afs.py").GetFullPath());
    }

    wxString MainFrame::GetPythonUnavailableMessage()
    {
        const wxString intro =
            "The validation/generation executables (AutoAPIFunctionDesigner_ValidateAFS and "
            "AutoAPIFunctionDesigner_CodeGen_1) were not found next to this application.\n"
            "Build the whole project to create them, or use Python as a fallback:\n\n";
        const wxString python = GetPythonExecutable();
        if (python.IsEmpty())
        {
            return intro +
                   "Python was not found when this application was built.\n\n"
                   "Activate your Python virtual environment (with pydantic, pyyaml and jinja2 installed) "
                   "and re-run CMake.";
        }
        if (!wxFileName::FileExists(python))
        {
            return intro +
                   "The Python executable configured at build time is no longer present:\n" +
                   python + "\n\nRe-run CMake with the virtual environment activated.";
        }
        const wxString toolsDir = ToolsDirectory();
        return intro + "The tools/ directory was not found next to the executable.\n\n"
               "Expected: " + toolsDir + "\n\nRebuild the project to copy it.";
    }

    long MainFrame::RunPythonScript(const wxString& script,
                                    const wxString& args,
                                    wxArrayString&  output,
                                    wxArrayString&  errors)
    {
        // Preferred: the stand-alone executable built from the script (no Python needed).
        const wxString tool = ToolExecutableFor(script);
        if (!tool.IsEmpty())
        {
            return wxExecute(wxString::Format("\"%s\" %s", tool, args), output, errors, wxEXEC_SYNC);
        }

        const wxString python    = GetPythonExecutable();
        const wxString toolsDir  = ToolsDirectory();
        const wxString scriptPath = wxFileName(toolsDir, script).GetFullPath();

        const wxString cmd = wxString::Format(
            "\"%s\" \"%s\" %s", python, scriptPath, args);

        return wxExecute(cmd, output, errors, wxEXEC_SYNC);
    }

    std::string  MainFrame::GetVssToolsVersion()
    {
    #ifdef _WIN32
        const char* cmd = getenv("VIRTUAL_ENV") ? "%USERPROFILE%\\venvs\\vss-tools\\Scripts\\pip.exe show vss-tools 2>NUL" : "pip show vss-tools 2>NUL";
        FILE* pipe = _popen(cmd, "r");
    #else

        const char* cmd = getenv("VIRTUAL_ENV") ? "$HOME/venvs/vss-tools/bin/pip show vss-tools 2>/dev/null" : "pip show vss-tools 2>/dev/null";
        FILE* pipe = popen(cmd, "r");
    #endif

        if (!pipe)
            return "";

        char buffer[256];
        std::string output;

        while (fgets(buffer, sizeof(buffer), pipe))
            output += buffer;

    #ifdef _WIN32
        _pclose(pipe);
    #else
        pclose(pipe);
    #endif

        std::regex versionRegex(R"(Version:\s*([^\r\n]+))");
        std::smatch match;

        if (std::regex_search(output, match, versionRegex))
            return match[1];

        return "";
    }

    void  MainFrame::ShowVssToolsVersion()
    {
        auto version = GetVssToolsVersion();
        if (version.find("6.1") == std::string::npos) 
        {
            wxMessageBox("vss-tools 6.1 required, found: " + version,
                    kApplicationName,
                    wxOK | wxICON_ERROR, this);     
        }
    }
} // namespace afd
