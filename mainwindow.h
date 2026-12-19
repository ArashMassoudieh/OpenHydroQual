/*
 * OpenHydroQual - Environmental Modeling Platform
 * Copyright (C) 2025 Arash Massoudieh
 * 
 * This file is part of OpenHydroQual.
 * 
 * OpenHydroQual is free software: you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or (at your
 * option) any later version.
 * 
 * If you use this file in a commercial product, you must purchase a
 * commercial license. Contact arash.massoudieh@enviroinformatics.co for details.
 */


#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include "System.h"
#include <QTreeWidget>
#include "propmodel.h"
#include "diagramview.h"
#include "ProgressWindow.h"
#ifndef QCharts
#include "plotter.h"
#else
#include "qplotwindow.h"
#endif
#include "GA.h"
#include "MCMC.h"
#ifdef GIFMOD_APP
#include "calibration.h"
#endif
#include "LM/LM.h"
#include "logwindow.h"
#include "aboutdialog.h"
#include "undodata.h"
#include "ItemPropertiesWidget.h"
#include <QDir>
#include <QSplitter>
#include <QDockWidget>

// An application built on these sources (e.g. GIFMod) may define its own
// RESOURCE_DIRECTORY before this header is read.
// The program icon, relative to RESOURCE_DIRECTORY; an application built on
// these sources (e.g. GIFMod) may define its own.
#ifndef APP_ICON_FILE
#define APP_ICON_FILE "/Icons/Aquifolium.png"
#endif

#ifndef RESOURCE_DIRECTORY
#ifdef windows_version
    #define RESOURCE_DIRECTORY qApp->applicationDirPath().toStdString()+"/../../resources"
#endif

#ifdef ubuntu_version
    #define RESOURCE_DIRECTORY \
        (QDir(QString::fromStdString(qApp->applicationDirPath().toStdString()+"/../resources")).exists() ? \
        qApp->applicationDirPath().toStdString()+"/../resources" : \
        qApp->applicationDirPath().toStdString()+"/../../resources")
#endif

#ifdef mac_version
    #define RESOURCE_DIRECTORY qApp->applicationDirPath().toStdString()+"/../resources"
#endif
#endif // RESOURCE_DIRECTORY


namespace Ui {
class MainWindow;
}

class Node;
class Edge;
class QLabel;

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow();
    PropModel *propModel() {return propmodel;}
    void resetPropModel() { propmodel = nullptr ;}
    System *GetSystem() {return &system;}
    bool AddLink(const QString &LinkName, const QString &sourceblock, const QString &targetblock, const QString &type, Edge* edge);
    UndoData undoData;
    void PopulatePropertyTable(QuanSet* quanset);
    void RecreateGraphicItemsFromSystem(bool zoom_all=true);
    /**
     * @brief The name of the node that represents an object in the diagram
     *
     * For a composite member this is the owning composite, which is what the
     * diagram actually draws; for anything else it is the object itself.
     */
    QString NodeNameFor(const std::string &objectname);
    void SetPropertyWindowTitle(const QString &title);
    void RefreshTreeView();
    QString resource_directory;
#ifdef QCharts
    QPlotWindow* Plot(TimeSeries<timeseriesprecision>& plotitem, bool allowtime = true);
    QPlotWindow* Plot(TimeSeries<timeseriesprecision>& plotitem, Quan* quan, bool allowtime = true);
    QPlotWindow* Plot(TimeSeries<timeseriesprecision>& plotmodeled, TimeSeries<timeseriesprecision>& plotobserved);
    QPlotWindow* Plot(TimeSeriesSet<timeseriesprecision>& plotitem, bool allowtime=true);
#else
    QPlotWindow* Plot(TimeSeries<timeseriesprecision>& plotitem, bool allowtime = true);
    QPlotWindow* Plot(TimeSeries<timeseriesprecision>& plotmodeled, TimeSeries<timeseriesprecision>& plotobserved);
    QPlotWindow* Plot(TimeSeriesSet<timeseriesprecision>& plotitem, bool allowtime=true);
#endif
    string CreateNewName(string type, bool allow_paranthesis = true);
    DiagramView* GetDiagramView() { return dView; }
    bool Log(const QString &s);
    bool LogError(const QString &s);
    bool LogAddDelete(const QString &s);
    void LogAllSystemErrors(ErrorHandler *errs=nullptr);
#ifndef QCharts
    QMap<QCPGraph *, plotformat> graphsClipboard;
#else
    QMap<QString, TimeSeries<timeseriesprecision>*> graphsClipboard = QMap<QString, TimeSeries<timeseriesprecision>*>();
#endif
    void SetPan(bool panmode) {actionpan->setChecked(panmode); if (!panmode) dView->setMode(Operation_Modes::NormalMode); dView->setModeCursor(); }
    void SetZoomWindow(bool panmode) {actionzoomwindow->setChecked(panmode); if (!panmode) dView->setMode(Operation_Modes::NormalMode); dView->setModeCursor(); }
    void addplugin(const QString &fileName);
    void ResetSystem();
    void InactivateUndo(bool yes=true);
    void InactivateRedo(bool yes=true);
    void AddStatetoUndoData();
    void SetActiveUndo();
    void SetPropertyWindowIcon(const QString &iconfilename);
    /**
     * @brief Flags the model as having unsaved changes (or as freshly saved/loaded)
     *
     * Updates the window title, where unsaved changes are shown with a trailing '*'.
     */
    void SetModified(bool modified = true);
    // Renames the Object Browser entry and the property panel header after an
    // object's Name property was edited. Does not rebuild the tree, because the
    // call comes from inside the property model the rebuild would delete.
    // Also points observations, objective functions, parameters and source
    // references that used the old name at the new one.
    void OnObjectRenamed(const QString &oldname, const QString &newname, QuanSet *quanset);
    bool IsModified() const { return modelModified; }
    /**
     * @brief Shows what the user is doing or what is selected, on the left of the status bar
     *
     * Cursor coordinates live in their own permanent label on the right, so these two
     * no longer overwrite each other.
     */
    void ShowStatusHint(const QString &hint);
    void ShowCursorPosition(int x, int y);
    /**
     * @brief Puts the selected link's type and endpoints in the status bar
     * @param edge the selected link, or nullptr to clear
     */
    void ShowSelectedEdge(Edge *edge);
    void ShowSelectedNode(Node *node);
    /** @brief Unchecks every link tool and drops the armed link type */
    void ClearLinkMode();
    /**
     * @brief Toolbar icon size choice, offered as Small/Large in the Options dialog
     *
     * Not persisted - every session starts on Small, which is the size the toolbars
     * have always used.
     */
    enum class ToolbarIconSize { Small, Large };
    ToolbarIconSize GetToolbarIconSize() const { return toolbarIconSize; }
    void SetToolbarIconSize(ToolbarIconSize size);
    QString* GetWorkingFolder()
    {
        return &workingfolder;
    }
    bool OpenModelFile(const QString &fileName) { return LoadModel(fileName); }
#ifdef GIFMOD_APP
    bool SaveLegacyModel(const QString &fileName);
    bool ExportOhqModel(const QString &fileName);
    QStringList lastExported;                 // files the last export wrote
    void ShowExperimentValues(bool modified); // after the experiment shown changed
#endif
private:
    logwindow *LogWindow;
    QDockWidget *logDock = nullptr;
    QLabel *cursorPositionLabel = nullptr;
    void SetupLogDock();
    void SetupStatusBar();
    /**
     * @brief Applies the translucent look while the log is floating over the diagram
     *
     * Window opacity only has an effect on top level windows, so it is applied when the
     * dock is undocked and dropped again when it is re docked.
     */
    void UpdateLogDockOpacity(bool floating);
    Ui::MainWindow *ui;
    System system;
    DiagramView* dView;
    QAction* actionpan = nullptr;
    QAction* actionzoomwindow = nullptr;
    bool Populate_TreeWidget();
    bool BuildObjectsToolBar();
    void addToolbarLabel(QToolBar* toolbar, const QString& text);
    bool ReCreateObjectsMenu();
    PropModel *propmodel = nullptr;
    // Object Browser item being renamed in place, and its name before the edit
    QTreeWidgetItem *renamingTreeItem = nullptr;
    QString renamingTreeOldName;
    bool StartTreeRename(QTreeWidgetItem *item);
    void Populate_General_ToolBar();
    string maintemplatefilename;
    vector<string> addedtemplatefilenames;
    string entitiesfilename;
    ProgressWindow *rtw = nullptr;
    /**
     * @brief Creates the progress window for a run, discarding the one from the previous run
     *
     * The window is deliberately not self-deleting on close: the solver holds this
     * pointer for the whole run, so it stays alive until the next run replaces it.
     */
    ProgressWindow *CreateProgressWindow();
    void closeEvent (QCloseEvent *event) override;
    /**
     * @brief True while "Export to C++" is driving an external build or solver run.
     *
     * onexporttocpp() pumps the event loop so its progress dialog stays live, which
     * would otherwise let a close event destroy this window while that function is
     * still on the stack holding `this` and stack-allocated widgets. closeEvent()
     * refuses to close while this is set.
     */
    bool cppExportInProgress = false;
    QString workingfolder = ".";
    bool modelModified = false;
    void UpdateWindowTitle();
    /**
     * @brief Offers to save a modified model before it is discarded
     * @return false if the user cancelled, in which case the caller must abort
     */
    bool MaybeSaveChanges();
    QModelIndex addParameterIndex(const QModelIndex &index = QModelIndex());
    QModelIndex tableitemrightckicked;
    std::unique_ptr<QMenu> menu;
    CGA<System> *optimizer;
    CMCMC<System> *mcmc;
#ifdef GIFMOD_APP
    // Calibration on every GIFMod experiment (src/calibration.h).
    gifmodui::ExperimentModel *gifmodModel = nullptr;
    CGA<gifmodui::ExperimentModel> *gifmodOptimizer = nullptr;
    CMCMC<gifmodui::ExperimentModel> *gifmodMcmc = nullptr;
#endif
    CLM<System> *lmoptimizer = nullptr;
    QString timeseriestobeshown;
    QString filename="";
    void SetFileName(const QString &_filename);
    void readRecentFilesList();
    void addToRecentFiles(QString fileName, bool addToFile);
    void writeRecentFilesList();
    QStringList recentFiles;
    void removeFromRecentList(QAction* selectedFileAction);
    bool LoadModel(QString fileName);
    void saveSceneToSvg(const QString &filename);
    bool CreateFileIfDoesNotExist(QString fileName);
    QAction* actionrun = nullptr;
    QAction* actionviz = nullptr;
    ItemPropertiesWidget *PropertiesWidget = nullptr;
    QSplitter *browserSplitter = nullptr;
    void SetupObjectBrowserSplitter();
    void SaveObjectBrowserSplitterState();
    QMap<QString, QToolBar*> categoryToolbars_;
    ToolbarIconSize toolbarIconSize = ToolbarIconSize::Small;
    /** @brief Edge length in pixels for the object toolbars (Blocks, Links, categories) */
    int ObjectToolbarIconExtent() const;
    /** @brief Edge length in pixels for the vertical File/View toolbar */
    int GeneralToolbarIconExtent() const;
    /** @brief Pushes the current choice onto every toolbar that exists right now */
    void ApplyToolbarIconSize();
    /**
     * @brief The object-creation actions rebuilt whenever the template set changes
     *
     * They are parented to the main window, so clearing the toolbars and menus that
     * show them does not destroy them; they are tracked here and deleted on rebuild.
     */
    QList<QAction*> toolbarObjectActions_;
    QList<QAction*> menuObjectActions_;

    struct NameConflict {
        QString objectType;      // e.g., "Block", "Link", "Parameter"
        QString objectName;      // Original conflicting name
        QString suggestedNewName; // Suggested replacement name
    };

    // Helper methods for import functionality
    QList<NameConflict> checkForNameConflicts(System* importSystem);
    bool resolveNameConflicts(Script& importScript, const QList<NameConflict>& conflicts);

    /**
     * @brief Appends selected objects from another .ohq file to the open model
     * @param reactions true: reactions and reaction parameters; false: sources
     *
     * The other file is parsed with Script and only its "create" commands of the
     * requested classes are executed on the open system (plus the constituents
     * and templates they need, after asking).
     */
    void importObjectsFromModelFile(bool reactions);

private slots:
    void on_check_object_browser();
    void on_check_showlogwindow();
    void on_object_browser_closed(bool visible);
    void onaddblock();
    void onaddcomposite();
    void onungroupcomposite();
    void onaddlink();
    void onaddsource();
    void onaddparameter();
    void onaddentity();
    void onaddobjectivefunction();
    void onaddobservation();
    void onaddconstituent();
    void onaddreaction();
    void onaddreactionparameter();
    void preparetreeviewMenu(const QPoint &pos);
    void onTreeSelectionChanged(QTreeWidgetItem *current);
    // In-place renaming in the Object Browser (double-click or F2)
    void onTreeItemDoubleClicked(QTreeWidgetItem *item, int column);
    void onTreeRenameShortcut();
    void onTreeItemChanged(QTreeWidgetItem *item, int column);
    void onzoomin();
    void onzoomout();
    void onzoomall(bool open_new=false);
    void onabout();
    void onpantriggered();
    void onzoomwindowtriggered();
    void onexporttocpp();
    void onsave();
    void onnormalmode();
    void onsaveas();
    void onsaveasJson();
    void onloadJson();
    void onexporttosvg();
    void onopen();
    void onnewproject();
    void onrunmodel();
    void onoptimize();
    void oninverserun();
    void onmcmc();
    void onlevenbergmarquardt();
    void onAddItemThroughTreeViewRightClick();
    void tablePropShowContextMenu(const QPoint&);
    void addParameter(QAction* item);
    void clearcombobox();
    void insertnumberasdate();
    void PlotTimeSeries();
    void loadnewtemplate();
    void addplugin();
    void adddefaultpluging();
    void optionsdialog();
    void loadresults();
    void showgraph();
    void onDeleteItem();
    void on_actionRecent_triggered();
    void on_Undo();
    void on_Redo();
    void onCreate2dArray();// Is called when 2D Array action is triggered
    void onConnectArrays();// Add Objects > Connect Two Arrays
    void oncomponentdescriptions();
    void onimport();
    void onImportReactions();
    void onImportSources();
    void onExportSources();
    void onVisualize();
};

QString localAppFolderAddress();

#endif // MAINWINDOW_H
