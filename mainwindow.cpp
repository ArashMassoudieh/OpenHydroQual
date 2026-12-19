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


#define openhydroqual_version "2.1.2"

// OHQ_LAST_MODIFIED comes from ohq_build_info.h, which OpenHydroQual.pro
// generates from the last commit date. Targets that do not generate it fall
// back to the compile date.
#if defined(__has_include)
#  if __has_include("ohq_build_info.h")
#    include "ohq_build_info.h"
#  endif
#endif
#ifndef OHQ_LAST_MODIFIED
#  define OHQ_LAST_MODIFIED __DATE__
#endif
#define last_modified OHQ_LAST_MODIFIED

#ifdef _WIN32
#include <windows.h>
#undef SetProp
#include <shlobj.h>
#pragma comment(lib, "shell32.lib")
#endif

#define RECENT "recentFiles.txt"

#ifndef max_num_recent_files
#define max_num_recent_files 15
#endif

#include "mainwindow.h"
#ifdef GIFMOD_APP
#include "gifmodui.h"
#include "experiments.h"
#include "gifmodtree.h"
#endif
#include "ui_mainwindow.h"
#include <string>
#include <QDebug>
#include "enums.h"
#include "utilityfuncs.h"
#include "propmodel.h"
#include "delegate.h"
#include "node.h"
#include "edge.h"
#include "Script.h"
#include "QFileDialog"
#include "ProgressWindow.h"
#ifndef QCharts
#include "plotter.h"
#else
#include "qplotwindow.h"
#endif
#include <QInputDialog>
#include <QSettings>
#include "wizard_select_dialog.h"
#ifndef Qt6
#include <QtSvg/QGraphicsSvgItem>
#include <QtSvg/QSvgGenerator>
#include <QtSvg/QSvgRenderer>
#else
#include <QGraphicsSvgItem>
#include <QSvgGenerator>
#include <QSvgRenderer>
#endif
#include "options.h"
#include <QFileInfo>
#include "gridgenerator.h"
#include "arrayconnector.h"
#include "metamodelhelpdialog.h"
#include "VisualizationDialog.h"
#include "CodeGenerator.h"
#include "toolchainprobe.h"
#include <QMessageBox>
#include <QShortcut>
#include <QSignalBlocker>
#include <QCloseEvent>
#include <QPushButton>
#include <QStandardPaths>
#include <QDirIterator>
#include <QDir>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDateTime>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QTimer>
#include <QFile>
#include <QFormLayout>
#include <QFuture>
#include <QLabel>
#include <QPlainTextEdit>
#include <QProcess>
#include <QProgressBar>
#include <QRegularExpression>
#include <QTextStream>
#include <QThread>
#include <QVector>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrent>
#include <algorithm>
#include <cmath>

using namespace std;

// ---------------------------------------------------------------------------
// Model > Export to C++...
// Compiles the currently loaded model into a standalone C++ solver project
// (see codegen/): a self-contained folder with the generated model header, the
// header-only runtime, a CMakeLists.txt (Linux/macOS make, Windows Visual
// Studio) and either main.cpp (executable) or a C-API wrapper (library). Every
// equation is hard-coded -- no expression interpreter -- which is what the
// digital-twin assimilation loop (OpenHydroTwin) will link for speed.
// ---------------------------------------------------------------------------
void MainWindow::onexporttocpp()
{
    if (system.BlockCount() == 0)
    {
        QMessageBox::warning(this, tr("Export to C++"),
                             tr("The model has no blocks. Build or open a model first."));
        return;
    }

    // 1. Where to create the project folder, and its name (created here).
    const QString parentDir = QFileDialog::getExistingDirectory(
        this, tr("Export to C++ -- choose where to create the project folder"));
    if (parentDir.isEmpty()) return;

    bool ok = false;
    const QString folderName = QInputDialog::getText(this, tr("Export to C++"),
        tr("Name of the new project folder (also used as the C++ class name):"),
        QLineEdit::Normal, "OHQModel", &ok).trimmed();
    if (!ok || folderName.isEmpty()) return;

    QDir parent(parentDir);
    const QString outDir = parent.filePath(folderName);
    if (QFileInfo::exists(outDir))
    {
        if (QMessageBox::question(this, tr("Export to C++"),
                tr("'%1' already exists. Overwrite its generated files?").arg(outDir))
            != QMessageBox::Yes)
            return;
    }
    else if (!parent.mkpath(folderName))
    {
        QMessageBox::critical(this, tr("Export to C++"),
                              tr("Cannot create folder '%1'.").arg(outDir));
        return;
    }

    // 2. Preflight the host toolchain.  Generating the project needs nothing but
    // a writable folder; building it needs CMake and a C++17 compiler, which many
    // machines running OpenHydroQual do not have.  Probing here -- before the user
    // configures anything -- turns "no toolchain" into a greyed-out checkbox with
    // an explanation, instead of a wall of CMake output after a long wait.
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const QString cmakeExe = ToolchainProbe::cmakePath();
    QApplication::restoreOverrideCursor();
    const bool canBuildHere = !cmakeExe.isEmpty();

    // 3. Export, build and validation options.  Validation is intentionally
    // model-independent: it uses the currently loaded System and the generic
    // CSV/observation interfaces emitted by CodeGenerator.
    QDialog options(this);
    options.setWindowTitle(tr("Export to C++"));
    auto *layout = new QFormLayout(&options);
    auto *targetBox = new QComboBox(&options);
    targetBox->addItems({tr("Executable"), tr("Static library"), tr("Shared library")});
    auto *buildBox = new QCheckBox(tr("Build generated project (Release)"), &options);
    auto *runBox = new QCheckBox(tr("Run after build"), &options);
    auto *compareBox = new QCheckBox(tr("Compare with the current OpenHydroQual model"), &options);
    auto *durationBox = new QComboBox(&options);
    durationBox->addItems({tr("Short test (10% of simulation)"), tr("Full simulation"), tr("Custom end time")});
    auto *customEnd = new QDoubleSpinBox(&options);
    customEnd->setDecimals(10);
    customEnd->setRange(-1e100, 1e100);
    customEnd->setValue(system.tstart() + 0.1 * (system.tend() - system.tstart()));
    customEnd->setEnabled(false);
    auto *relTol = new QDoubleSpinBox(&options);
    relTol->setDecimals(6); relTol->setRange(0.0, 1.0); relTol->setValue(0.02);
    relTol->setToolTip(tr("Allowed fractional difference (0.02 = 2%). Generated and interpreted solvers use independent adaptive time-step paths."));
    auto *absTol = new QDoubleSpinBox(&options);
    absTol->setDecimals(10); absTol->setRange(0.0, 1e100); absTol->setValue(1e-4);
    absTol->setToolTip(tr("Absolute allowance for values close to zero, in the state variable's model units."));
    layout->addRow(tr("Target:"), targetBox);
    layout->addRow(QString(), buildBox);
    layout->addRow(QString(), runBox);
    layout->addRow(QString(), compareBox);
    layout->addRow(tr("Validation duration:"), durationBox);
    layout->addRow(tr("Custom end time (model units):"), customEnd);
    layout->addRow(tr("Relative tolerance:"), relTol);
    layout->addRow(tr("Absolute tolerance:"), absTol);

    // Toolchain status: always shown, so the absence of a compiler is visible
    // before the export rather than discovered after it.
    auto *toolchainLabel = new QLabel(&options);
    toolchainLabel->setWordWrap(true);
    if (canBuildHere) {
        const QString v = ToolchainProbe::cmakeVersion();
        toolchainLabel->setText(tr("Build toolchain: CMake %1 found.").arg(v.isEmpty() ? tr("(unknown version)") : v));
        toolchainLabel->setToolTip(cmakeExe);
        toolchainLabel->setStyleSheet("color: #2e7d32;");
    } else {
        toolchainLabel->setText(ToolchainProbe::unavailableReason());
        toolchainLabel->setToolTip(ToolchainProbe::installHint());
        toolchainLabel->setStyleSheet("color: #b26a00;");
        const QString reason = ToolchainProbe::unavailableReason();
        for (QCheckBox* box : {buildBox, runBox, compareBox}) {
            box->setChecked(false);
            box->setEnabled(false);
            box->setToolTip(reason);
        }
    }
    layout->addRow(QString(), toolchainLabel);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &options);
    layout->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &options, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &options, &QDialog::reject);
    connect(durationBox, QOverload<int>::of(&QComboBox::currentIndexChanged),
            customEnd, [customEnd](int i) { customEnd->setEnabled(i == 2); });
    auto updateOptions = [=]() {
        // Without a toolchain every build-dependent option stays off; the export
        // itself is unaffected.
        const bool executable = targetBox->currentIndex() == 0 && canBuildHere;
        buildBox->setEnabled(canBuildHere);
        runBox->setEnabled(executable);
        compareBox->setEnabled(executable);
        durationBox->setEnabled(executable && compareBox->isChecked());
        customEnd->setEnabled(executable && compareBox->isChecked() && durationBox->currentIndex() == 2);
        relTol->setEnabled(executable && compareBox->isChecked());
        absTol->setEnabled(executable && compareBox->isChecked());
        if (!canBuildHere) buildBox->setChecked(false);
        if (!executable) { runBox->setChecked(false); compareBox->setChecked(false); }
        if (runBox->isChecked() || compareBox->isChecked()) buildBox->setChecked(true);
        if (compareBox->isChecked()) runBox->setChecked(true);
    };
    connect(targetBox, QOverload<int>::of(&QComboBox::currentIndexChanged), &options, [=](int){ updateOptions(); });
    connect(runBox, &QCheckBox::toggled, &options, [=](bool){ updateOptions(); });
    connect(compareBox, &QCheckBox::toggled, &options, [=](bool){ updateOptions(); });
    updateOptions();
    if (options.exec() != QDialog::Accepted) return;

    const bool asLibrary = targetBox->currentIndex() != 0;
    const bool shared = targetBox->currentIndex() == 2;
    const bool buildAfterExport = buildBox->isChecked();
    const bool runAfterBuild = runBox->isChecked();
    const bool compare = compareBox->isChecked();
    double testEnd = system.tend();
    if (durationBox->currentIndex() == 0)
        testEnd = system.tstart() + 0.1 * (system.tend() - system.tstart());
    else if (durationBox->currentIndex() == 2)
        testEnd = customEnd->value();
    if (testEnd <= system.tstart() || testEnd > system.tend()) {
        QMessageBox::warning(this, tr("Export to C++"),
                             tr("The validation end time must be after the start and no later than the model end."));
        return;
    }

    // 3. Class name: a C++ identifier derived from the folder name.
    QString cls;
    for (const QChar& ch : folderName)
        cls += (ch.isLetterOrNumber() || ch == QChar('_')) ? ch : QChar('_');
    if (cls.isEmpty() || cls[0].isDigit()) cls.prepend("Model_");

    // 4. Generate. Keep a visible, live progress surface: generation, CMake
    // and both solver runs can otherwise make the application appear frozen.
    //
    // This function pumps the event loop from here on, so guard the window
    // against being destroyed underneath us, and make sure the guard is cleared
    // on every exit path including an exception.
    struct ExportGuard {
        bool* flag;
        explicit ExportGuard(bool* f) : flag(f) { *flag = true; }
        ~ExportGuard() { *flag = false; }
    } exportGuard(&cppExportInProgress);

    QDialog progressDialog(this);
    progressDialog.setWindowTitle(tr("C++ export and validation"));
    progressDialog.setMinimumSize(720, 430);
    progressDialog.setModal(true);
    auto *progressLayout = new QVBoxLayout(&progressDialog);
    auto *stageLabel = new QLabel(&progressDialog);
    auto *progressBar = new QProgressBar(&progressDialog);
    const int totalSteps = 1 + (buildAfterExport ? 2 : 0)
                             + (runAfterBuild ? 1 : 0) + (compare ? 2 : 0);
    int currentStage = 0;
    progressBar->setRange(0, totalSteps);
    auto *elapsedLabel = new QLabel(&progressDialog);
    auto *details = new QPlainTextEdit(&progressDialog);
    details->setReadOnly(true);
    details->setPlaceholderText(tr("Build and solver output will appear here."));
    progressLayout->addWidget(stageLabel);
    progressLayout->addWidget(progressBar);
    progressLayout->addWidget(elapsedLabel);
    progressLayout->addWidget(details, 1);

    // Cancel: an external compiler or a generated solver that will not converge
    // must never leave the user with Task Manager as the only way out.  The flag
    // is polled by the process loop below, which kills the child process.
    bool cancelRequested = false;
    auto *cancelButton = new QPushButton(tr("Cancel"), &progressDialog);
    auto *cancelRow = new QHBoxLayout();
    cancelRow->addStretch();
    cancelRow->addWidget(cancelButton);
    progressLayout->addLayout(cancelRow);
    connect(cancelButton, &QPushButton::clicked, &progressDialog, [&]() {
        cancelRequested = true;
        cancelButton->setEnabled(false);
        cancelButton->setText(tr("Cancelling..."));
    });
    // Closing the dialog (Esc or the title-bar X) means the same thing as Cancel;
    // it must not let the loop below keep running invisibly.
    connect(&progressDialog, &QDialog::rejected, &progressDialog, [&]() { cancelRequested = true; });

    QElapsedTimer totalTimer; totalTimer.start();
    auto setStage = [&](const QString& text) {
        ++currentStage;
        stageLabel->setText(tr("Step %1 of %2: %3").arg(currentStage).arg(totalSteps).arg(text));
        progressBar->setValue(currentStage - 1);
        elapsedLabel->setText(tr("Elapsed: %1 s").arg(totalTimer.elapsed() / 1000.0, 0, 'f', 1));
        details->appendPlainText("\n[" + QString::number(totalTimer.elapsed() / 1000.0, 'f', 1) + " s] " + text);
        QCoreApplication::processEvents();
    };
    progressDialog.show();
    setStage(tr("Generating the standalone C++ project"));

    ohqcg::GenOptions opt;
    opt.className     = cls.toStdString();
    opt.outputDir     = outDir.toStdString();
    opt.emitProject   = true;
    opt.asLibrary     = asLibrary;
    opt.sharedLibrary = shared;
    try
    {
        ohqcg::CodeGenerator().generate(system, opt);
    }
    catch (const std::exception& e)
    {
        progressDialog.close();
        QMessageBox::critical(this, tr("Export to C++"),
                              tr("Code generation failed:\n%1").arg(e.what()));
        Log(QString("Export to C++ failed: ") + e.what());
        return;
    }
    catch (...)
    {
        // Nothing here is expected to throw a non-std exception, but the whole
        // point of this pass is that an unfamiliar machine never takes the
        // application down with it.
        progressDialog.close();
        QMessageBox::critical(this, tr("Export to C++"),
                              tr("Code generation failed with an unrecognized error."));
        Log("Export to C++ failed with an unrecognized error.");
        return;
    }

    // Everything past this point is optional. The project itself is now on disk
    // and buildable elsewhere, so a failure here is reported as a partial
    // success -- never as a lost export.
    auto reportPartialSuccess = [&](const QString& title, const QString& summary,
                                    const QString& detail) {
        progressDialog.close();
        QMessageBox box(this);
        box.setIcon(QMessageBox::Warning);
        box.setWindowTitle(title);
        box.setText(summary);
        box.setInformativeText(
            tr("The generated project was written to:\n%1\n\nIt is self-contained and can "
               "be built on any machine with CMake and a C++17 compiler.").arg(outDir));
        if (!detail.isEmpty()) box.setDetailedText(detail);
        box.setStandardButtons(QMessageBox::Ok);
        box.exec();
        Log(title + ": " + summary);
    };

    QString report;
    if (buildAfterExport)
    {
        // How a child process ended.  The caller needs to tell these apart: a
        // non-zero exit is a build or model problem worth showing the log for,
        // while NotStarted, TimedOut and Cancelled are environment problems that
        // deserve their own plain-language message.
        enum class RunResult { Ok, NotStarted, Failed, TimedOut, Cancelled };

        // Runs `program` to completion while keeping the progress dialog live.
        // Honours the Cancel button and a per-stage wall-clock cap; a child that
        // will not die politely is killed.  timeoutMs <= 0 means no cap.
        auto runProcess = [&](const QString& program, const QStringList& arguments,
                              const QString& cwd, QString *captured,
                              qint64 timeoutMs) -> RunResult {
            QProcess process;
            process.setWorkingDirectory(cwd);
            process.setProcessChannelMode(QProcess::MergedChannels);
            process.start(program, arguments);

            // Short start timeout: a missing or unrunnable binary should be
            // diagnosed in a moment, not after the default 30 s freeze.
            if (!process.waitForStarted(5000)) {
                const QString why = process.errorString();
                if (captured) *captured = why;
                details->appendPlainText(tr("Could not start '%1': %2").arg(program, why));
                return RunResult::NotStarted;
            }

            QElapsedTimer stageTimer; stageTimer.start();
            QString allOutput;
            auto drain = [&]() {
                const QString chunk = QString::fromLocal8Bit(process.readAll());
                if (!chunk.isEmpty()) { allOutput += chunk; details->appendPlainText(chunk.trimmed()); }
            };

            RunResult verdict = RunResult::Ok;
            while (!process.waitForFinished(100)) {
                drain();
                if (cancelRequested) {
                    details->appendPlainText(tr("Cancelled by user; stopping '%1'.").arg(program));
                    verdict = RunResult::Cancelled;
                    break;
                }
                if (timeoutMs > 0 && stageTimer.elapsed() > timeoutMs) {
                    details->appendPlainText(
                        tr("'%1' exceeded its %2 s time limit and was stopped.")
                            .arg(program).arg(timeoutMs / 1000));
                    verdict = RunResult::TimedOut;
                    break;
                }
                elapsedLabel->setText(tr("Elapsed: %1 s").arg(totalTimer.elapsed() / 1000.0, 0, 'f', 1));
                QCoreApplication::processEvents();
            }

            if (verdict != RunResult::Ok) {
                // terminate() first so MSBuild/ninja can clean up their own
                // children; kill() is the fallback for one that ignores it.
                process.terminate();
                if (!process.waitForFinished(3000)) {
                    process.kill();
                    process.waitForFinished(2000);
                }
                drain();
                if (captured) *captured = allOutput;
                return verdict;
            }

            drain();
            if (captured) *captured = allOutput;
            const bool clean = process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
            return clean ? RunResult::Ok : RunResult::Failed;
        };

        // Wall-clock caps. Generous enough that a slow machine compiling a large
        // model is never cut off, tight enough that a wedged process cannot hold
        // the application forever.
        const qint64 configureTimeoutMs = 5  * 60 * 1000;
        const qint64 compileTimeoutMs   = 30 * 60 * 1000;
        const qint64 solverTimeoutMs    = 60 * 60 * 1000;

        QString buildLog;
        // Validation owns this build tree. Recreate it on every run so an
        // exported project that was moved, renamed, or generated inside an
        // existing folder can never reuse a CMakeCache.txt pointing elsewhere.
        //
        // A stale tree that will not delete (a file handle held by a previous
        // MSBuild, an indexer, or antivirus) used to abort the whole export.
        // Fall back to a fresh, uniquely named tree instead: a leftover folder
        // is a far smaller problem than discarding a successful generation.
        QString buildFolderName = ".ohq_build";
        QDir oldBuild(QDir(outDir).filePath(buildFolderName));
        if (oldBuild.exists() && !oldBuild.removeRecursively()) {
            buildFolderName = ".ohq_build_" + QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss");
            details->appendPlainText(
                tr("The previous build folder is locked and could not be removed; "
                   "using a fresh one instead: %1").arg(buildFolderName));
        }
        const QString buildDir = QDir(outDir).filePath(buildFolderName);
        details->appendPlainText(tr("Clean validation build folder: %1").arg(buildDir));
        details->appendPlainText(tr("Using CMake: %1").arg(cmakeExe));

        setStage(tr("Configuring the generated project with CMake"));
        RunResult status = runProcess(cmakeExe, {"-S", ".", "-B", buildFolderName,
                                                 "-DCMAKE_BUILD_TYPE=Release"},
                                      outDir, &buildLog, configureTimeoutMs);

        if (status == RunResult::Cancelled) {
            reportPartialSuccess(tr("Export to C++"),
                tr("The build was cancelled."), buildLog.right(20000));
            return;
        }
        if (status == RunResult::NotStarted) {
            // CMake was present at preflight but cannot be launched now: it was
            // uninstalled, moved, or is blocked by policy. Re-probe so a later
            // export sees the truth.
            ToolchainProbe::cmakePath(true);
            reportPartialSuccess(tr("Export to C++"),
                tr("CMake could not be started, so the generated project was not built."),
                buildLog + "\n\n" + ToolchainProbe::installHint());
            return;
        }
        if (status == RunResult::TimedOut) {
            reportPartialSuccess(tr("Export to C++"),
                tr("CMake did not finish configuring within %1 minutes and was stopped.")
                    .arg(configureTimeoutMs / 60000),
                buildLog.right(20000));
            return;
        }
        if (status == RunResult::Failed) {
            // A missing compiler looks like an ordinary non-zero exit, so the
            // known "this machine is missing a tool" signatures are translated
            // into plain language; anything else is shown as-is.
            const QString explained = ToolchainProbe::explainConfigureFailure(buildLog);
            if (!explained.isEmpty()) {
                reportPartialSuccess(tr("Export to C++"), explained,
                                     ToolchainProbe::installHint() + "\n\n"
                                         + tr("CMake output:\n") + buildLog.right(20000));
            } else {
                reportPartialSuccess(tr("C++ build failed"),
                    tr("The project was generated, but CMake could not configure it."),
                    buildLog.right(20000));
            }
            return;
        }

        setStage(tr("Compiling the generated solver in Release mode"));
        QString compileLog;
        status = runProcess(cmakeExe, {"--build", buildFolderName, "--config", "Release"},
                            outDir, &compileLog, compileTimeoutMs);
        buildLog += compileLog;

        if (status == RunResult::Cancelled) {
            reportPartialSuccess(tr("Export to C++"),
                tr("The build was cancelled."), buildLog.right(20000));
            return;
        }
        if (status == RunResult::TimedOut) {
            reportPartialSuccess(tr("Export to C++"),
                tr("The compiler did not finish within %1 minutes and was stopped.")
                    .arg(compileTimeoutMs / 60000),
                buildLog.right(20000));
            return;
        }
        if (status != RunResult::Ok) {
            const QString explained = ToolchainProbe::explainConfigureFailure(compileLog);
            reportPartialSuccess(tr("C++ build failed"),
                explained.isEmpty()
                    ? tr("The project was generated, but its Release build failed.")
                    : explained,
                buildLog.right(20000));
            return;
        }
        report += tr("Release build: PASS\n");

        if (runAfterBuild && !asLibrary)
        {
            const QString validationDir = QDir(outDir).filePath(
                "validation/" + QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss"));
            if (!QDir().mkpath(validationDir)) {
                reportPartialSuccess(tr("C++ validation"),
                    tr("The project was built, but the validation-results folder could "
                       "not be created:\n%1").arg(validationDir),
                    QString());
                return;
            }

            // Locate the solver the build just produced.  The single-config and
            // multi-config generators put it in different places, and Ninja or
            // MinGW put it somewhere else again -- so probe the likely paths and
            // then search the build tree, rather than launching a guess and
            // reporting a successful build as "process failed to start".
#ifdef _WIN32
            const QString exeName = cls + "_solver.exe";
#else
            const QString exeName = cls + "_solver";
#endif
            QString solver;
            const QStringList candidates = {
                QDir(buildDir).filePath("Release/" + exeName),
                QDir(buildDir).filePath(exeName),
                QDir(buildDir).filePath("bin/" + exeName),
                QDir(buildDir).filePath("bin/Release/" + exeName)
            };
            for (const QString& candidate : candidates)
                if (QFileInfo(candidate).isFile()) { solver = candidate; break; }
            if (solver.isEmpty()) {
                QDirIterator it(buildDir, QStringList() << exeName, QDir::Files,
                                QDirIterator::Subdirectories);
                if (it.hasNext()) solver = it.next();
            }
            if (solver.isEmpty()) {
                reportPartialSuccess(tr("C++ validation"),
                    tr("The build reported success, but '%1' could not be found in the "
                       "build folder, so it was not run.").arg(exeName),
                    tr("Searched under:\n%1").arg(buildDir));
                return;
            }

            const QString generatedCsv = QDir(validationDir).filePath("generated.csv");
            details->appendPlainText(tr("Validation results: %1").arg(validationDir));
            details->appendPlainText(tr("Generated solver: %1").arg(solver));
            setStage(tr("Running the generated C++ solver"));
            QElapsedTimer generatedTimer; generatedTimer.start();
            QString runLog;
            const double endForRun = compare ? testEnd : system.tend();
            const RunResult runStatus = runProcess(solver,
                {generatedCsv, QString::number(endForRun, 'g', 17)}, outDir, &runLog,
                solverTimeoutMs);
            const double generatedWallSeconds = generatedTimer.nsecsElapsed() / 1e9;
            if (runStatus == RunResult::Cancelled) {
                reportPartialSuccess(tr("Export to C++"),
                    tr("The build succeeded; the validation run was cancelled."),
                    runLog.right(20000));
                return;
            }
            if (runStatus == RunResult::TimedOut) {
                reportPartialSuccess(tr("Export to C++"),
                    tr("The build succeeded, but the generated solver did not finish "
                       "within %1 minutes and was stopped. The model may not be "
                       "converging at this end time.").arg(solverTimeoutMs / 60000),
                    runLog.right(20000));
                return;
            }
            if (runStatus != RunResult::Ok) {
                reportPartialSuccess(tr("Generated solver failed"),
                    tr("The build succeeded, but the generated solver did not run to "
                       "completion."),
                    runLog.right(20000));
                return;
            }
            double generatedSeconds = generatedWallSeconds;
            const QRegularExpression solveTime("solve=([0-9]+(?:\\.[0-9]+)?)\\s*s");
            const QRegularExpressionMatch solveMatch = solveTime.match(runLog);
            if (solveMatch.hasMatch()) generatedSeconds = solveMatch.captured(1).toDouble();
            report += tr("Generated run: PASS (solve %1 s; process wall %2 s)\n")
                          .arg(generatedSeconds, 0, 'f', 3).arg(generatedWallSeconds, 0, 'f', 3);
            report += tr("Validation files: %1\n").arg(validationDir);

            if (compare)
            {
                setStage(tr("Running the interpreted reference model"));
                System interpreted(system);
                interpreted.SetSystemSettings();
                // SetSystemSettings reloads simulation_end_time from the model's
                // settings object, so the benchmark override must be applied
                // afterwards. Otherwise a short generated run is accidentally
                // compared with a full interpreted run.
                interpreted.tend() = testEnd;
                interpreted.SetSilent(true);
                interpreted.SetRecordResults(false);
                interpreted.SetNumThreads(1);
                QElapsedTimer interpretedTimer; interpretedTimer.start();
                const bool applyParameters = interpreted.ParametersCount() > 0;
                QFuture<bool> interpretedFuture = QtConcurrent::run(
                    [&interpreted, applyParameters]() { return interpreted.Solve(applyParameters); });
                bool interpretedCancelled = false;
                while (!interpretedFuture.isFinished()) {
                    elapsedLabel->setText(tr("Elapsed: %1 s — interpreted model is running")
                                              .arg(totalTimer.elapsed() / 1000.0, 0, 'f', 1));
                    if (cancelRequested && !interpretedCancelled) {
                        // The interpreted solver polls this flag; the future is
                        // still waited on below so the thread is never abandoned.
                        interpreted.stop_triggered = true;
                        interpretedCancelled = true;
                        details->appendPlainText(tr("Cancelled by user; stopping the interpreted run."));
                    }
                    QCoreApplication::processEvents();
                    QThread::msleep(100);
                }
                const bool interpretedOk = interpretedFuture.result();
                const double interpretedSeconds = interpretedTimer.nsecsElapsed() / 1e9;
                if (interpretedCancelled) {
                    reportPartialSuccess(tr("Export to C++"),
                        tr("The build and the generated run succeeded; the comparison was "
                           "cancelled."), report);
                    return;
                }
                if (!interpretedOk) {
                    reportPartialSuccess(tr("C++ validation"),
                        tr("The build and the generated run succeeded, but the interpreted "
                           "reference run failed, so the comparison was stopped."), report);
                    return;
                }

                setStage(tr("Comparing states, masses, and observations"));
                auto readCsv = [](const QString& path, QStringList& headers,
                                  QVector<QVector<double>>& rows) -> bool {
                    QFile f(path);
                    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return false;
                    QTextStream in(&f);
                    if (in.atEnd()) return false;
                    headers = in.readLine().trimmed().split(',');
                    while (!in.atEnd()) {
                        const QString line = in.readLine().trimmed();
                        if (line.isEmpty()) continue;
                        const QStringList fields = line.split(',');
                        if (fields.size() != headers.size()) continue;
                        QVector<double> row; row.reserve(fields.size());
                        bool ok = true;
                        for (const QString& field : fields) {
                            bool numberOk = false; const double value = field.toDouble(&numberOk);
                            ok = ok && numberOk; row.push_back(value);
                        }
                        if (ok) rows.push_back(row);
                    }
                    return !rows.isEmpty();
                };

                const QString finalStatePath = generatedCsv.left(generatedCsv.lastIndexOf('.')) + "_final.csv";
                QStringList stateHeaders; QVector<QVector<double>> stateRows;
                if (!readCsv(finalStatePath, stateHeaders, stateRows)) {
                    reportPartialSuccess(tr("C++ validation"),
                        tr("The build and both runs completed, but the generated "
                           "final-state CSV could not be read, so no comparison was made."),
                        tr("Expected file:\n%1").arg(finalStatePath));
                    return;
                }
                const QVector<double>& finalRow = stateRows.last();
                const double generatedEndTime = finalRow.isEmpty() ? 0.0 : finalRow[0];
                const double terminalTimeGap = std::fabs(interpreted.GetTime() - generatedEndTime);
                const double terminalTimeAllowance = std::max(1e-9, 2.0 * std::fabs(interpreted.dt0()));
                const bool terminalTimesMatch = terminalTimeGap <= terminalTimeAllowance;
                auto csvName = [](QString value) {
                    value.replace('"', "\"\"");
                    return "\"" + value + "\"";
                };
                QStringList comparisonRows;
                comparisonRows << "category,name,interpreter,generated,absolute_error,allowed_error,tolerance_ratio";
                double worstRatio = 0.0; QString worstName;
                double largestAbsoluteError = 0.0, largestRelativeError = 0.0;
                QString largestAbsoluteName, largestRelativeName;
                int comparedStates = 0, comparisonsWithinTolerance = 0;
                for (unsigned int b = 0; b < interpreted.BlockCount(); ++b) {
                    const QString name = QString::fromStdString(interpreted.block(b)->GetName()) + ":Storage";
                    const int col = stateHeaders.indexOf(name);
                    if (col < 0 || col >= finalRow.size()) continue;
                    const double expected = interpreted.block(b)->GetVal("Storage", Expression::timing::past);
                    const double actual = finalRow[col];
                    const double allowed = absTol->value() + relTol->value() * std::max(std::fabs(expected), std::fabs(actual));
                    const double absoluteError = std::fabs(expected - actual);
                    const double ratio = absoluteError / std::max(allowed, 1e-300);
                    const double relativeError = absoluteError /
                        std::max({std::fabs(expected), std::fabs(actual), absTol->value()});
                    if (ratio > worstRatio) { worstRatio = ratio; worstName = name; }
                    if (absoluteError > largestAbsoluteError) {
                        largestAbsoluteError = absoluteError; largestAbsoluteName = name;
                    }
                    if (relativeError > largestRelativeError) {
                        largestRelativeError = relativeError; largestRelativeName = name;
                    }
                    if (ratio <= 1.0) ++comparisonsWithinTolerance;
                    comparisonRows << QString("final_state,%1,%2,%3,%4,%5,%6")
                        .arg(csvName(name))
                        .arg(expected, 0, 'g', 17).arg(actual, 0, 'g', 17)
                        .arg(absoluteError, 0, 'g', 17)
                        .arg(allowed, 0, 'g', 17).arg(ratio, 0, 'g', 17);
                    ++comparedStates;
                }

                int comparedMasses = 0;
                for (unsigned int b = 0; b < interpreted.BlockCount(); ++b) {
                    for (unsigned int j = 0; j < interpreted.ConstituentsCount(); ++j) {
                        const std::string constituentName = interpreted.constituent(j)->GetName();
                        const QString name = QString::fromStdString(interpreted.block(b)->GetName()) + ":"
                                           + QString::fromStdString(constituentName) + ":mass";
                        const int col = stateHeaders.indexOf(name);
                        if (col < 0 || col >= finalRow.size()) continue;
                        const double expected = interpreted.block(b)->GetVal(
                            "mass", constituentName, Expression::timing::past);
                        const double actual = finalRow[col];
                        const double allowed = absTol->value() + relTol->value()
                                             * std::max(std::fabs(expected), std::fabs(actual));
                        const double absoluteError = std::fabs(expected - actual);
                        const double ratio = absoluteError / std::max(allowed, 1e-300);
                        const double relativeError = absoluteError /
                            std::max({std::fabs(expected), std::fabs(actual), absTol->value()});
                        if (ratio > worstRatio) { worstRatio = ratio; worstName = name; }
                        if (absoluteError > largestAbsoluteError) {
                            largestAbsoluteError = absoluteError; largestAbsoluteName = name;
                        }
                        if (relativeError > largestRelativeError) {
                            largestRelativeError = relativeError; largestRelativeName = name;
                        }
                        if (ratio <= 1.0) ++comparisonsWithinTolerance;
                        comparisonRows << QString("constituent_mass,%1,%2,%3,%4,%5,%6")
                            .arg(csvName(name))
                            .arg(expected, 0, 'g', 17).arg(actual, 0, 'g', 17)
                            .arg(std::fabs(expected - actual), 0, 'g', 17)
                            .arg(allowed, 0, 'g', 17).arg(ratio, 0, 'g', 17);
                        ++comparedMasses;
                    }
                }

                int comparedObs = 0;
                const QString obsPath = generatedCsv.left(generatedCsv.lastIndexOf('.')) + "_observations.csv";
                QStringList obsHeaders; QVector<QVector<double>> obsRows;
                if (readCsv(obsPath, obsHeaders, obsRows)) {
                    for (unsigned int i = 0; i < interpreted.ObservationsCount(); ++i) {
                        const QString name = QString::fromStdString(interpreted.observation(i)->GetName());
                        const int col = obsHeaders.indexOf(name);
                        if (col < 0) continue;
                        auto *series = interpreted.observation(i)->GetModeledTimeSeries();
                        double obsWorstRatio = 0.0, obsExpected = 0.0, obsActual = 0.0, obsAllowed = 0.0;
                        for (const QVector<double>& row : obsRows) {
                            if (row.size() <= col || row.isEmpty()) continue;
                            const double expected = series->interpol(row[0]);
                            const double actual = row[col];
                            const double allowed = absTol->value() + relTol->value() * std::max(std::fabs(expected), std::fabs(actual));
                            const double ratio = std::fabs(expected - actual) / std::max(allowed, 1e-300);
                            if (ratio > worstRatio) { worstRatio = ratio; worstName = name; }
                            if (ratio > obsWorstRatio) {
                                obsWorstRatio = ratio; obsExpected = expected;
                                obsActual = actual; obsAllowed = allowed;
                            }
                        }
                        comparisonRows << QString("observation_series,%1,%2,%3,%4,%5,%6")
                            .arg(csvName(name))
                            .arg(obsExpected, 0, 'g', 17).arg(obsActual, 0, 'g', 17)
                            .arg(std::fabs(obsExpected - obsActual), 0, 'g', 17)
                            .arg(obsAllowed, 0, 'g', 17).arg(obsWorstRatio, 0, 'g', 17);
                        const double obsAbsoluteError = std::fabs(obsExpected - obsActual);
                        const double obsRelativeError = obsAbsoluteError /
                            std::max({std::fabs(obsExpected), std::fabs(obsActual), absTol->value()});
                        if (obsAbsoluteError > largestAbsoluteError) {
                            largestAbsoluteError = obsAbsoluteError; largestAbsoluteName = name;
                        }
                        if (obsRelativeError > largestRelativeError) {
                            largestRelativeError = obsRelativeError; largestRelativeName = name;
                        }
                        if (obsWorstRatio <= 1.0) ++comparisonsWithinTolerance;
                        ++comparedObs;
                    }
                }

                const bool parity = terminalTimesMatch && comparedStates > 0 && worstRatio <= 1.0;
                report += tr("Interpreted run: PASS (%1 s)\n").arg(interpretedSeconds, 0, 'f', 3);
                report += tr("Terminal times: interpreted=%1, generated=%2\n")
                              .arg(interpreted.GetTime(), 0, 'g', 17)
                              .arg(generatedEndTime, 0, 'g', 17);
                report += tr("Terminal-time check: %1 (gap=%2; allowance=%3)\n")
                              .arg(terminalTimesMatch ? tr("PASS") : tr("FAIL"))
                              .arg(terminalTimeGap, 0, 'g', 8)
                              .arg(terminalTimeAllowance, 0, 'g', 8);
                report += tr("Speedup: %1x\n").arg(interpretedSeconds / std::max(generatedSeconds, 1e-12), 0, 'f', 2);
                report += tr("Compared: %1 final states, %2 constituent masses, %3 observation series\n")
                              .arg(comparedStates).arg(comparedMasses).arg(comparedObs);
                const int totalComparisons = comparedStates + comparedMasses + comparedObs;
                report += tr("Selected tolerances: relative=%1% and absolute=%2\n")
                              .arg(100.0 * relTol->value(), 0, 'g', 6)
                              .arg(absTol->value(), 0, 'g', 10);
                report += tr("Comparisons within tolerance: %1 of %2\n")
                              .arg(comparisonsWithinTolerance).arg(totalComparisons);
                report += tr("Largest absolute difference: %1 (%2)\n")
                              .arg(largestAbsoluteError, 0, 'g', 8).arg(largestAbsoluteName);
                report += tr("Largest relative difference: %1% (%2)\n")
                              .arg(100.0 * largestRelativeError, 0, 'g', 6).arg(largestRelativeName);
                report += tr("Numerical agreement: %1\n").arg(parity ? tr("PASS") : tr("FAIL"));
                report += tr("Worst tolerance ratio: %1 (%2)\n")
                              .arg(worstRatio, 0, 'g', 6).arg(worstName);
                if (comparedObs == 0)
                    report += tr("Warning: no matching observation series were available; agreement is based on final states.\n");

                QFile detailsFile(QDir(validationDir).filePath("comparison_details.csv"));
                if (detailsFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
                    QTextStream detailsStream(&detailsFile);
                    detailsStream << comparisonRows.join('\n') << '\n';
                }
            }
            QFile reportFile(QDir(validationDir).filePath("comparison_report.txt"));
            if (reportFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
                QTextStream reportStream(&reportFile);
                reportStream << report << "\nGenerated solver output:\n" << runLog;
            }
        }
    }
    progressBar->setValue(totalSteps);
    elapsedLabel->setText(tr("Completed in %1 s").arg(totalTimer.elapsed() / 1000.0, 0, 'f', 1));
    QCoreApplication::processEvents();
    progressDialog.close();
    const QString target = asLibrary ? (shared ? tr("shared library") : tr("static library"))
                                     : tr("executable");
    if (!canBuildHere)
        report += tr("Not built here: no CMake was found on this machine.\n");
    QMessageBox::information(this, tr("Export to C++"),
        tr("Generated a standalone C++ %1 project in:\n%2\n\n%3"
           "Build it with CMake:\n"
           "  Linux/macOS:  cmake -S . -B build && cmake --build build\n"
           "  Windows:      cmake -S . -B build -G \"Visual Studio 17 2022\" -A x64\n"
           "                cmake --build build --config Release\n\n"
           "See README.md in the folder for the API.").arg(target, outDir, report.isEmpty() ? QString() : report + "\n"));
    Log("Exported model to C++ (" + target + "): " + outDir);
}

MainWindow::MainWindow(QWidget *parent) :
    QMainWindow(parent),
    ui(new Ui::MainWindow)
{
    setStyleSheet(
        "QToolBar {"
        "    background: qlineargradient(x1:0, y1:0, x2:0, y2:1,"
        "                                 stop:0 #f8f9fa, stop:1 #e9ecef);"
        "    border: none;"
        "    border-bottom: 1px solid #dee2e6;"
        "    spacing: 3px;"
        "    padding: 4px;"
        "}"
        "QToolBar::separator {"
        "    background: #dee2e6;"
        "    width: 1px;"
        "    margin: 4px 8px;"
        "}"
        "QToolButton {"
        "    background: transparent;"
        "    border: 1px solid transparent;"
        "    border-radius: 4px;"
        "    padding: 6px;"
        "    margin: 2px;"
        "}"
        "QToolButton:hover {"
        "    background: #e3f2fd;"
        "    border: 1px solid #90caf9;"
        "}"
        "QToolButton:pressed {"
        "    background: #bbdefb;"
        "}"
        "QToolButton:checked {"
        "    background: #2196F3;"
        "    color: white;"
        "}"
    );
    
    ui->setupUi(this);

    removeToolBar(ui->BlocksToolBar);
    removeToolBar(ui->LinksToolBar);
    removeToolBar(ui->SourcesToolBar);
    removeToolBar(ui->mainToolBar);

    // Row 1: Blocks
    addToolBar(Qt::TopToolBarArea, ui->BlocksToolBar);

    // Row 2: Links  
    addToolBarBreak(Qt::TopToolBarArea);
    addToolBar(Qt::TopToolBarArea, ui->LinksToolBar);

    // Row 3: Sources and other categories (all on same row initially)
    addToolBarBreak(Qt::TopToolBarArea);
    addToolBar(Qt::TopToolBarArea, ui->SourcesToolBar);
    // Other toolbars will be added dynamically in BuildObjectsToolBar()

    // Hide mainToolBar
    ui->mainToolBar->setVisible(false);

    resource_directory = QString::fromStdString(RESOURCE_DIRECTORY);
    qDebug()<<"Resource Directory: " << resource_directory;
    QIcon mainicon(QString::fromStdString(RESOURCE_DIRECTORY) + "/Icons/Aquifolium.png");
    workingfolder = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    setWindowIcon(mainicon);
    dView = new DiagramView(ui->centralWidget,this);
    dView->setObjectName(QStringLiteral("graphicsView"));
    ui->horizontalLayout->addWidget(dView);
    LogWindow = new logwindow(this);
    SetupLogDock();
    SetupStatusBar();

    maintemplatefilename = RESOURCE_DIRECTORY + "/main_components.json";
    qDebug()<<QString::fromStdString(maintemplatefilename);
    entitiesfilename = RESOURCE_DIRECTORY + "/settings.json";
    system.DefaultTemplatePath() = RESOURCE_DIRECTORY + "/";
    qDebug()<<QString::fromStdString(entitiesfilename);
    Log("Default Template Location is set to '" + QString::fromStdString(system.DefaultTemplatePath()) + "'");
    if (system.GetQuanTemplate(maintemplatefilename)) //Read the template from modelfilename
    {
        Log("Template was successfully loaded from '" + QString::fromStdString(maintemplatefilename) + "'");
    }
    else {
        LogError("Template" + QString::fromStdString(maintemplatefilename) + "' was not loaded properly");
    }
#ifdef GIFMOD_APP
    {
        const string gifmodtemplate = RESOURCE_DIRECTORY + "/" + gifmodui::ComponentsFile();
        if (system.AppendQuanTemplate(gifmodtemplate))
            Log("GIFMod components were loaded from '" + QString::fromStdString(gifmodtemplate) + "'");
        else
            LogError("GIFMod components could not be loaded from '" + QString::fromStdString(gifmodtemplate) + "'");
    }
#endif
    qDebug()<<"Main Template loaded";
    if (system.ReadSystemSettingsTemplate(entitiesfilename)) //Read the system settings
    {
        qDebug()<<"Setting successfully loaded";
        Log("Setting was successfully loaded from '" + QString::fromStdString(entitiesfilename) + "'");
    }
    else
    {
        LogError("Failed to load the setting file '" + QString::fromStdString(entitiesfilename) + "'");
    }
    qDebug()<<"Settings Loaded";
    qDebug()<<"Refreshing Tree...";
    RefreshTreeView();
    //connect(ui->treeWidget, SIGNAL(closeEvent()),ui->actionObject_Browser, SLOT())

    connect(ui->actionObject_Browser,SIGNAL(triggered()),this,SLOT(on_check_object_browser()));
    connect(ui->actionLog_Window,SIGNAL(triggered()),this,SLOT(on_check_showlogwindow()));
    connect(ui->dockWidget_3,SIGNAL(visibilityChanged(bool)),this,SLOT(on_object_browser_closed(bool)));
    ui->treeWidget->setContextMenuPolicy(Qt::CustomContextMenu);
    BuildObjectsToolBar();
    ReCreateObjectsMenu();
    connect(ui->treeWidget,SIGNAL(customContextMenuRequested(const QPoint&)),this,SLOT(preparetreeviewMenu(const QPoint&)));
    connect(ui->treeWidget,SIGNAL(itemClicked(QTreeWidgetItem*, int)),this,SLOT(onTreeSelectionChanged(QTreeWidgetItem*)));
    // Objects are renamed in place by double-clicking them or pressing F2. Edits are
    // started only from StartTreeRename, which checks that the item may be renamed.
    ui->treeWidget->setEditTriggers(QAbstractItemView::NoEditTriggers);
    connect(ui->treeWidget,SIGNAL(itemDoubleClicked(QTreeWidgetItem*, int)),this,SLOT(onTreeItemDoubleClicked(QTreeWidgetItem*, int)));
    connect(ui->treeWidget,SIGNAL(itemChanged(QTreeWidgetItem*, int)),this,SLOT(onTreeItemChanged(QTreeWidgetItem*, int)));
    {
        QShortcut *renameshortcut = new QShortcut(QKeySequence(Qt::Key_F2), ui->treeWidget);
        renameshortcut->setContext(Qt::WidgetShortcut);
        connect(renameshortcut, SIGNAL(activated()), this, SLOT(onTreeRenameShortcut()));
    }

    connect(ui->actionOpen,SIGNAL(triggered()),this,SLOT(onopen()));
    connect(ui->actionImport, SIGNAL(triggered()), this, SLOT(onimport()));
    {
        // File menu: partial imports from another model file, and source export
        QAction *importReactionsAction = new QAction(tr("Import Reactions and Reaction Parameters..."), this);
        QAction *importSourcesAction = new QAction(tr("Import Sources..."), this);
        QAction *exportSourcesAction = new QAction(tr("Export Sources..."), this);
        importReactionsAction->setToolTip(tr("Append the reactions and reaction parameters of another .ohq file to this model"));
        importSourcesAction->setToolTip(tr("Append the sources of another .ohq file to this model"));
        exportSourcesAction->setToolTip(tr("Write this model's sources to an .ohq file that can be imported into another model"));
        QList<QAction*> fileActions = ui->menuFilw->actions();
        int importIndex = fileActions.indexOf(ui->actionImport);
        QAction *before = (importIndex >= 0 && importIndex + 1 < fileActions.size()) ? fileActions[importIndex + 1] : nullptr;
        ui->menuFilw->insertAction(before, importReactionsAction);
        ui->menuFilw->insertAction(before, importSourcesAction);
        ui->menuFilw->insertAction(before, exportSourcesAction);
        connect(importReactionsAction, SIGNAL(triggered()), this, SLOT(onImportReactions()));
        connect(importSourcesAction, SIGNAL(triggered()), this, SLOT(onImportSources()));
        connect(exportSourcesAction, SIGNAL(triggered()), this, SLOT(onExportSources()));
    }
    connect(ui->actionSave,SIGNAL(triggered()),this,SLOT(onsave()));
    connect(ui->actionSave_as,SIGNAL(triggered()),this,SLOT(onsaveas()));
    connect(ui->actionSave_State_to_Json,SIGNAL(triggered()),this,SLOT(onsaveasJson()));
    connect(ui->actionLoad_Json,SIGNAL(triggered()),this,SLOT(onloadJson()));
    connect(ui->actionExport_to_SVG,SIGNAL(triggered()),this,SLOT(onexporttosvg()));
    connect(ui->actionExport_to_Cpp,SIGNAL(triggered()),this,SLOT(onexporttocpp()));
    connect(ui->actionAbout,SIGNAL(triggered()),this,SLOT(onabout()));
    connect(ui->actionUndo,SIGNAL(triggered()),this,SLOT(on_Undo()));
    connect(ui->actionRedo,SIGNAL(triggered()),this,SLOT(on_Redo()));
    connect(ui->actionCreate_2D_Array,SIGNAL(triggered()),this,SLOT(onCreate2dArray()));
    connect(ui->actionConnect_Two_Arrays,&QAction::triggered,this,&MainWindow::onConnectArrays);
    connect(this,SIGNAL(closed()),this,SLOT(onclosed()));
    connect(ui->actionLoad_a_new_template,SIGNAL(triggered()),this,SLOT(loadnewtemplate()));
    connect(ui->actionAddPlugin,SIGNAL(triggered()),this,SLOT(addplugin()));
    connect(ui->actionAdd_plugin,SIGNAL(triggered()),this,SLOT(adddefaultpluging()));
    connect(ui->actionOptions,SIGNAL(triggered()),this,SLOT(optionsdialog()));
    connect(ui->actionOpen_Results,SIGNAL(triggered()),this,SLOT(loadresults()));
    connect(ui->actionNew_Project,SIGNAL(triggered()),this,SLOT(onnewproject()));
    connect(ui->actionVisualize, &QAction::triggered, this, &MainWindow::onVisualize);
    ui->actionVisualize->setEnabled(false);
    connect(ui->actionComponent_description, &QAction::triggered,this, &MainWindow::oncomponentdescriptions);
    PropertiesWidget = new ItemPropertiesWidget(ui->dockWidgetContents_3);
    PropertiesWidget->tableView()->setContextMenuPolicy(Qt::CustomContextMenu);
    SetupObjectBrowserSplitter();
    connect(PropertiesWidget->tableView(), SIGNAL(customContextMenuRequested(const QPoint&)), this, SLOT(tablePropShowContextMenu(const QPoint&)));

    PropertiesWidget->tableView()->setItemDelegateForColumn(1,new Delegate(this,this));
    Populate_General_ToolBar();
    readRecentFilesList();
    undoData = UndoData(this);
    undoData.AppendtoLast(&system);
    if (undoData.active==0) InactivateUndo();
    if (undoData.active==undoData.Systems.size()-1) InactivateRedo();
    qDebug()<<graphsClipboard.size();
    graphsClipboard.clear();
    SetModified(false);


}

void MainWindow::InactivateUndo(bool yes)
{
    ui->actionUndo->setEnabled(!yes);
    ui->actionUndo->setDisabled(yes);
}

void MainWindow::InactivateRedo(bool yes)
{
    ui->actionRedo->setEnabled(!yes);
    ui->actionRedo->setDisabled(yes);
}

ProgressWindow *MainWindow::CreateProgressWindow()
{
    // Each run used to leave its progress window behind; only one is ever needed, so
    // the previous run's window goes away when a new run starts.
    if (rtw)
    {
        rtw->close();
        delete rtw;
        rtw = nullptr;
    }
    rtw = new ProgressWindow(this);
    return rtw;
}

void MainWindow::SetupObjectBrowserSplitter()
{
    // The object browser tree and the properties panel used to be stacked in a plain
    // QVBoxLayout, which made the boundary between them fixed. Moving them into a
    // vertical splitter lets the user drag that boundary.
    browserSplitter = new QSplitter(Qt::Vertical, ui->dockWidgetContents_3);
    browserSplitter->setObjectName("browserSplitter");
    browserSplitter->setChildrenCollapsible(false);
    browserSplitter->setHandleWidth(6);

    ui->verticalLayout->removeWidget(ui->treeWidget);
    browserSplitter->addWidget(ui->treeWidget);
    browserSplitter->addWidget(PropertiesWidget);

    // Keep both panes usable no matter where the handle is dropped.
    ui->treeWidget->setMinimumHeight(60);
    PropertiesWidget->setMinimumHeight(60);
    browserSplitter->setStretchFactor(0, 1);
    browserSplitter->setStretchFactor(1, 1);

    ui->verticalLayout->addWidget(browserSplitter);

    QSettings settings("OpenHydroQual", "OpenHydroQual");
    const QByteArray state = settings.value("ObjectBrowser/splitterState").toByteArray();
    if (!state.isEmpty())
        browserSplitter->restoreState(state);
    else
        browserSplitter->setSizes({ 300, 300 });
}

void MainWindow::SetupLogDock()
{
    // The log used to be a free floating dialog that covered the diagram and could get
    // lost behind the main window. As a dock it parks at the bottom, and can still be
    // dragged out to float over the diagram - translucently, see UpdateLogDockOpacity().
    logDock = new QDockWidget(tr("Log"), this);
    logDock->setObjectName("logDock");
    logDock->setAllowedAreas(Qt::BottomDockWidgetArea | Qt::TopDockWidgetArea);
    logDock->setWidget(LogWindow);

    // A status strip, not a panel: small by default and cheap to give space back.
    LogWindow->setMinimumHeight(40);
    logDock->setMinimumHeight(60);

    addDockWidget(Qt::BottomDockWidgetArea, logDock);
    resizeDocks({ logDock }, { 120 }, Qt::Vertical);

    connect(logDock, &QDockWidget::topLevelChanged, this, &MainWindow::UpdateLogDockOpacity);
    connect(logDock, &QDockWidget::visibilityChanged,
            ui->actionLog_Window, &QAction::setChecked);
    ui->actionLog_Window->setChecked(true);
}

void MainWindow::SetupStatusBar()
{
    // Cursor coordinates get their own permanent slot on the right; the message area on
    // the left is then free for what the user is doing or what is selected, instead of
    // the two fighting over the same space on every mouse move.
    cursorPositionLabel = new QLabel(this);
    cursorPositionLabel->setMinimumWidth(120);
    cursorPositionLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    statusBar()->addPermanentWidget(cursorPositionLabel);
}

void MainWindow::ShowStatusHint(const QString &hint)
{
    statusBar()->showMessage(hint);
}

void MainWindow::ShowCursorPosition(int x, int y)
{
    if (cursorPositionLabel)
        cursorPositionLabel->setText(QString("x: %1  y: %2").arg(x).arg(y));
}

void MainWindow::ShowSelectedEdge(Edge *edge)
{
    if (!edge || !edge->object())
    {
        statusBar()->clearMessage();
        return;
    }

    const QString type = QString::fromStdString(edge->object()->GetType());
    const QString name = QString::fromStdString(edge->object()->GetName());
    QString from, to;
    if (edge->sourceNode()) from = edge->sourceNode()->Name();
    if (edge->destNode())   to   = edge->destNode()->Name();

    if (!from.isEmpty() && !to.isEmpty())
        ShowStatusHint(tr("Link selected - %1 '%2':  %3  →  %4").arg(type, name, from, to));
    else
        ShowStatusHint(tr("Link selected - %1 '%2'").arg(type, name));
}

void MainWindow::ShowSelectedNode(Node *node)
{
    if (!node || !node->object())
    {
        statusBar()->clearMessage();
        return;
    }
    ShowStatusHint(tr("%1 selected - '%2'")
                       .arg(QString::fromStdString(node->object()->GetType()),
                            QString::fromStdString(node->object()->GetName())));
}

void MainWindow::UpdateLogDockOpacity(bool floating)
{
    if (!logDock) return;
    // Fully opaque while docked; see-through once it is floating over the diagram.
    logDock->setWindowOpacity(floating ? 0.80 : 1.0);
}

void MainWindow::SaveObjectBrowserSplitterState()
{
    if (!browserSplitter) return;
    QSettings settings("OpenHydroQual", "OpenHydroQual");
    settings.setValue("ObjectBrowser/splitterState", browserSplitter->saveState());
}


void MainWindow::ResetSystem()
{
    system = System();
    system.clear();
    system.addedtemplates.clear();
    addedtemplatefilenames = system.addedtemplates;

    maintemplatefilename = RESOURCE_DIRECTORY + "/main_components.json";
    entitiesfilename = RESOURCE_DIRECTORY + "/settings.json";
    system.DefaultTemplatePath() = RESOURCE_DIRECTORY + "/";


    Log("Default Template Location is set to '" + QString::fromStdString(system.DefaultTemplatePath()) + "'");
    if (system.GetQuanTemplate(maintemplatefilename)) //Read the template from modelfilename
    {
        Log("Template was successfully loaded from '" + QString::fromStdString(maintemplatefilename) + "'");
    }
    else {
        LogError("Template" + QString::fromStdString(maintemplatefilename) + "' was not loaded properly");
    }
#ifdef GIFMOD_APP
    {
        const string gifmodtemplate = RESOURCE_DIRECTORY + "/" + gifmodui::ComponentsFile();
        if (system.AppendQuanTemplate(gifmodtemplate))
            Log("GIFMod components were loaded from '" + QString::fromStdString(gifmodtemplate) + "'");
        else
            LogError("GIFMod components could not be loaded from '" + QString::fromStdString(gifmodtemplate) + "'");
    }
#endif
    if (system.ReadSystemSettingsTemplate(entitiesfilename)) //Read the system settings
    {
        Log("Setting was successfully loaded from '" + QString::fromStdString(entitiesfilename) + "'");
    }
    else
    {
        LogError("Failed to load the setting file '" + QString::fromStdString(entitiesfilename) + "'");
    }

    RefreshTreeView();


}

MainWindow::~MainWindow()
{
    if (rtw)
        rtw->close();
    if (logDock)
        logDock->close();
    delete ui;
}

void MainWindow::tablePropShowContextMenu(const QPoint&pos)
{
    QModelIndex i1 = PropertiesWidget->tableView()->indexAt(pos);
    int row = i1.row();
    QModelIndex i2 = i1.sibling(row, 1);
    tableitemrightckicked = i2;
    if (i1.column() == 0)
    {
        menu = std::unique_ptr<QMenu>(new QMenu(this));

        QMenu *estimatesMenu = new QMenu("Parameters");
        menu->addMenu(estimatesMenu);
        estimatesMenu->setEnabled(false);
        // Parameters bind at composite level only: a member's value is
        // overwritten by its composite's mappings on every ApplyParameters().
        bool bindable = (propmodel == nullptr) || !propmodel->IsReadOnly();
        if (bindable && i2.data(CustomRoleCodes::Role::EstimateCode).toBool())
        {
            for (unsigned int i=0 ; i< GetSystem()->ParametersCount(); i++)
                estimatesMenu->addAction(QString::fromStdString(GetSystem()->Parameters()[i]->GetName()));// , this, SLOT(addParameter()));
            //addParameterIndex(i1); // tableProp->indexAt(pos));
            connect(estimatesMenu, SIGNAL(triggered(QAction*)), this, SLOT(addParameter(QAction*)));
            estimatesMenu->setEnabled(true);
        }

        menu->exec(PropertiesWidget->tableView()->mapToGlobal(pos));
    }
    if (i1.column() == 1)
    {
        menu = std::unique_ptr<QMenu>(new QMenu(this));

        if (PropertiesWidget->tableView()->model()->data(tableitemrightckicked,CustomRoleCodes::TypeRole).toString().contains("ComboBox"))
        {
            QAction* action = menu->addAction("Clear");
            connect(action,SIGNAL(triggered()),this, SLOT(clearcombobox()));
            menu->exec(PropertiesWidget->tableView()->mapToGlobal(pos));
        }
        if (PropertiesWidget->tableView()->model()->data(tableitemrightckicked,CustomRoleCodes::TypeRole).toString().contains("DateTime"))
        {
            QAction* action = menu->addAction("Insert in numeric format");
            connect(action,SIGNAL(triggered()),this, SLOT(insertnumberasdate()));
            menu->exec(PropertiesWidget->tableView()->mapToGlobal(pos));
        }
        if (PropertiesWidget->tableView()->model()->data(tableitemrightckicked,CustomRoleCodes::TypeRole).toString().contains("Browser"))
        {
            QAction* action = menu->addAction("Plot");
            connect(action,SIGNAL(triggered()),this, SLOT(PlotTimeSeries()));
            menu->exec(PropertiesWidget->tableView()->mapToGlobal(pos));
        }
    }
}

void MainWindow::clearcombobox()
{
    PropertiesWidget->tableView()->model()->setData(tableitemrightckicked, "");
}

void MainWindow::insertnumberasdate()
{
    // Start from the current value (the cell shows it as a date, e.g. "Dec 29 2012"), and allow any spreadsheet day
    // number up to 31 Dec 9999 (the old limit of 20000 refused dates after 1954, e.g. 40179 = 1 Jan 2010).
    QString shown = PropertiesWidget->tableView()->model()->data(tableitemrightckicked).toString();
    bool isnumber = false;
    double current = shown.toDouble(&isnumber);
    if (!isnumber)
    {
        QDate d = QDate::fromString(shown, "MMM dd yyyy");
        current = d.isValid() ? QDate2Xldate(QDateTime(d, QTime(0, 0))) : 0;
    }
    bool ok = false;
    double x = QInputDialog::getDouble(this,"Date/Time Value: ","Date/Time value", current, 0, 2958465, 4, &ok);
    if (!ok) return;   // Cancel used to write the starting value back (and, before, 0)
    // 12 significant digits: QString::number's default of 6 rounds a day number to 0.1 day (41272.58 -> 41272.6)
    PropertiesWidget->tableView()->model()->setData(tableitemrightckicked, QString::number(x, 'g', 12));
}

void MainWindow::PlotTimeSeries()
{
    QString timeseriesfilename = PropertiesWidget->tableView()->model()->data(tableitemrightckicked,CustomRoleCodes::fullFileNameRole).toString();
    QString objectname = PropertiesWidget->tableView()->model()->data(tableitemrightckicked,CustomRoleCodes::ObjectName).toString();
    QString varname = PropertiesWidget->tableView()->model()->data(tableitemrightckicked,CustomRoleCodes::VariableName).toString();

    Quan* quan = GetSystem()->object(objectname.toStdString())->Variable(varname.toStdString());

    if (quan->GetTimeSeries() != nullptr)
    {
#ifndef QCharts
        Plotter* plot = Plot(*quan->GetTimeSeries());
#else
        QPlotWindow* plot = Plot(*quan->GetTimeSeries(), quan);  // Pass the Quan object
#endif
        plot->SetYAxisTitle(varname);
    }



}

void MainWindow::addParameter(QAction* item)
{
    QString parameter = item->text();
    PropertiesWidget->tableView()->model()->setData(tableitemrightckicked, parameter, CustomRoleCodes::setParamRole);
    menu->hide();
    menu->setVisible(false);

}

QModelIndex MainWindow::addParameterIndex(const QModelIndex &index)
{
    static QModelIndex parameterIndex;
    if (index != QModelIndex()) parameterIndex = index;
    return parameterIndex;
}



bool MainWindow::Populate_TreeWidget()
{
    ui->treeWidget->clear();
    QStringList treeitems = system.QGetAllCategoryTypes();
    for (int i=0; i<treeitems.count(); i++)
    {
        QTreeWidgetItem *Item = new QTreeWidgetItem(ui->treeWidget);
        Item->setText(0,treeitems[i]);
        Item->setData(0,Qt::UserRole,"main");
        ui->treeWidget->addTopLevelItem(Item);
    }
    return true;
}

/**
 * @brief Identifies a tree item by the names along its path, e.g. "Blocks/Pond (1)"
 *
 * RefreshTreeView() rebuilds the tree from scratch, so item pointers cannot be used
 * to carry expansion and selection across a refresh; these paths can.
 */
static QString TreeItemPath(const QTreeWidgetItem *item)
{
    QString path = item->text(0);
    for (const QTreeWidgetItem *p = item->parent(); p != nullptr; p = p->parent())
        path.prepend(p->text(0) + "/");
    return path;
}

static void CollectExpandedTreeItems(const QTreeWidgetItem *item, QStringList &expanded)
{
    if (item->isExpanded())
        expanded.append(TreeItemPath(item));
    for (int i=0; i<item->childCount(); i++)
        CollectExpandedTreeItems(item->child(i), expanded);
}

static void RestoreTreeItemState(QTreeWidget *tree, QTreeWidgetItem *item,
                                 const QStringList &expanded, const QString &current)
{
    const QString path = TreeItemPath(item);
    if (expanded.contains(path))
        item->setExpanded(true);
    if (!current.isEmpty() && path == current)
        tree->setCurrentItem(item);
    for (int i=0; i<item->childCount(); i++)
        RestoreTreeItemState(tree, item->child(i), expanded, current);
}

void MainWindow::on_check_object_browser()
{
    //ui->actionObject_Browser->setChecked(!ui->actionObject_Browser->isChecked());
    if (ui->actionObject_Browser->isChecked())
        ui->dockWidget_3->show();
    else
        ui->dockWidget_3->hide();

}

void MainWindow::on_check_showlogwindow()
{
    if (!logDock) return;
    if (ui->actionLog_Window->isChecked())
        logDock->show();
    else
        logDock->hide();

}

void MainWindow::on_object_browser_closed(bool visible)
{
    ui->actionObject_Browser->setChecked(visible);
}

bool MainWindow::BuildObjectsToolBar()
{
    // Toolbar clear() only detaches these actions - they belong to the main window and
    // would otherwise pile up on every rebuild.
    qDeleteAll(toolbarObjectActions_);
    toolbarObjectActions_.clear();

    ui->mainToolBar->clear();
    ui->BlocksToolBar->clear();
    ui->LinksToolBar->clear();
    ui->SourcesToolBar->clear();

    // Clear any existing category toolbars
    for (QToolBar* toolbar : categoryToolbars_.values())
    {
        removeToolBar(toolbar);
        delete toolbar;
    }
    categoryToolbars_.clear();

    // Set smaller icon size and text style for standard toolbars
    const int iconextent = ObjectToolbarIconExtent();
    for (QToolBar* toolbar : { ui->BlocksToolBar, ui->LinksToolBar, ui->SourcesToolBar }) {
        toolbar->setIconSize(QSize(iconextent, iconextent));
        toolbar->setToolButtonStyle(Qt::ToolButtonIconOnly);
        toolbar->setVisible(true);
        toolbar->setStyleSheet(
            "QToolBar {"
            "    spacing: 2px;"
            "}"
            "QToolButton {"
            "    padding: 2px;"
            "    margin: 1px;"
            "    border-radius: 3px;"
            "}"
            "QToolButton:hover {"
            "    background: #e3f2fd;"
            "    border: 1px solid #90caf9;"
            "}"
            "QToolButton:pressed {"
            "    background: #bbdefb;"
            "}"
            "QToolButton:checked {"
            "    background: #2196F3;"
            "    color: white;"
            "}"
        );
    }

    // Add compact labels to toolbars
    addToolbarLabel(ui->BlocksToolBar, "Blocks:");
    addToolbarLabel(ui->LinksToolBar, "Links:");
    addToolbarLabel(ui->SourcesToolBar, "Sources:");

    // Build Blocks toolbar
    for (unsigned int i = 0; i < system.GetAllBlockTypes().size(); i++)
    {
#ifdef GIFMOD_APP
        if (!gifmodui::IsGIFModBlockType(system.GetAllBlockTypes()[i]))
            continue;
#endif
        QAction* action = new QAction(this);
        toolbarObjectActions_.append(action);
        action->setObjectName(QString::fromStdString(system.GetAllBlockTypes()[i]));
        QIcon icon;

        QString iconFileName = QString::fromStdString(system.GetModel(system.GetAllBlockTypes()[i])->IconFileName());
        QString iconPath;

        if (iconFileName.contains("/"))
            iconPath = iconFileName;
        else
            iconPath = QString::fromStdString(RESOURCE_DIRECTORY + "/Icons/") + iconFileName;

        if (!QFile::exists(iconPath))
            LogError("Icon file '" + iconPath + "' was not found!");
        else
            icon.addFile(iconPath, QSize(), QIcon::Normal, QIcon::Off);

        action->setIcon(icon);
        action->setToolTip(QString::fromStdString(system.GetModel(system.GetAllBlockTypes()[i])->Description()));
        action->setText(QString::fromStdString(system.GetAllBlockTypes()[i]));
        ui->BlocksToolBar->addAction(action);
        connect(action, SIGNAL(triggered()), this, SLOT(onaddblock()));
    }

    // Composites sit on the Blocks toolbar: the user drops and wires them
    // exactly like a block.
    if (system.GetAllCompositeTypes().size() > 0)
    {
        ui->BlocksToolBar->addSeparator();
        for (unsigned int i = 0; i < system.GetAllCompositeTypes().size(); i++)
        {
            string compositetype = system.GetAllCompositeTypes()[i];
            QAction* action = new QAction(this);
            toolbarObjectActions_.append(action);
            action->setObjectName(QString::fromStdString(compositetype));
            QIcon icon;

            QString iconFileName = QString::fromStdString(system.GetModel(compositetype)->IconFileName());
            QString iconPath;

            if (iconFileName.contains("/"))
                iconPath = iconFileName;
            else
                iconPath = QString::fromStdString(RESOURCE_DIRECTORY + "/Icons/") + iconFileName;

            if (!QFile::exists(iconPath))
                LogError("Icon file '" + iconPath + "' was not found!");
            else
                icon.addFile(iconPath, QSize(), QIcon::Normal, QIcon::Off);

            action->setIcon(icon);
            action->setToolTip(QString::fromStdString(system.GetModel(compositetype)->Description()));
            action->setText(QString::fromStdString(compositetype));
            ui->BlocksToolBar->addAction(action);
            connect(action, SIGNAL(triggered()), this, SLOT(onaddcomposite()));
        }
    }

    // Build Links toolbar
#ifdef GIFMOD_APP
    {
        // GIFMod has one connector tool; the flow law follows from the blocks it joins.
        QAction* action = new QAction(this);
        toolbarObjectActions_.append(action);
        action->setCheckable(true);
        action->setObjectName(gifmodui::ConnectorTool());
        action->setIcon(QIcon(QString::fromStdString(RESOURCE_DIRECTORY + "/Icons/GIFMod_connector.png")));
        action->setToolTip(tr("Connector: click the source block, then the target block"));
        action->setText(tr("Connector"));
        ui->LinksToolBar->addAction(action);
        connect(action, SIGNAL(triggered()), this, SLOT(onaddlink()));
    }
    for (unsigned int i = 0; i < 0; i++)
#else
    for (unsigned int i = 0; i < system.GetAllLinkTypes().size(); i++)
#endif
    {
        QAction* action = new QAction(this);
        toolbarObjectActions_.append(action);
        action->setCheckable(true);
        action->setObjectName(QString::fromStdString(system.GetAllLinkTypes()[i]));
        QIcon icon;

        QString iconFileName = QString::fromStdString(system.GetModel(system.GetAllLinkTypes()[i])->IconFileName());
        QString iconPath;

        if (iconFileName.contains("/"))
            iconPath = iconFileName;
        else
            iconPath = QString::fromStdString(RESOURCE_DIRECTORY + "/Icons/") + iconFileName;

        if (!QFile::exists(iconPath))
            LogError("Icon file '" + iconPath + "' was not found!");
        else
            icon.addFile(iconPath, QSize(), QIcon::Normal, QIcon::Off);

        action->setIcon(icon);
        action->setToolTip(QString::fromStdString(system.GetModel(system.GetAllLinkTypes()[i])->Description()));
        action->setText(QString::fromStdString(system.GetAllLinkTypes()[i]));
        ui->LinksToolBar->addAction(action);
        connect(action, SIGNAL(triggered()), this, SLOT(onaddlink()));
    }

    // Build other category toolbars - each category gets its own toolbar
    for (unsigned int j = 0; j < system.QGetAllCategoryTypes().size(); j++)
    {
        string typecategory = system.QGetAllCategoryTypes()[j].toStdString();

        if (typecategory != "Blocks" && typecategory != "Connectors" && typecategory != "Settings" && !typecategory.empty()
#ifdef GIFMOD_APP
            && typecategory != "Model-specific"
#endif
            )
        {
            if (system.GetAllTypesOf(typecategory).size() > 0)
            {
                QToolBar* categoryToolbar = nullptr;
                QString categoryName = QString::fromStdString(typecategory);

                // Use SourcesToolBar for Sources, create new toolbars for others
                if (typecategory == "Sources")
                {
                    categoryToolbar = ui->SourcesToolBar;
                }
                else
                {
                    // Create new toolbar for this category
                    categoryToolbar = new QToolBar(categoryName, this);
                    categoryToolbar->setObjectName(categoryName + "ToolBar");
                    categoryToolbar->setIconSize(QSize(iconextent, iconextent));
                    categoryToolbar->setToolButtonStyle(Qt::ToolButtonIconOnly);
                    categoryToolbar->setMovable(true);
                    categoryToolbar->setFloatable(true);
                    categoryToolbar->setStyleSheet(
                        "QToolBar {"
                        "    spacing: 2px;"
                        "}"
                        "QToolButton {"
                        "    padding: 2px;"
                        "    margin: 1px;"
                        "    border-radius: 3px;"
                        "}"
                        "QToolButton:hover {"
                        "    background: #e3f2fd;"
                        "    border: 1px solid #90caf9;"
                        "}"
                        "QToolButton:pressed {"
                        "    background: #bbdefb;"
                        "}"
                        "QToolButton:checked {"
                        "    background: #2196F3;"
                        "    color: white;"
                        "}"
                    );

                    // Add to main window on the same row as Sources (no break)
                    addToolBar(Qt::TopToolBarArea, categoryToolbar);

                    // Store in map for cleanup later
                    categoryToolbars_[categoryName] = categoryToolbar;

                    // Add label to this toolbar
                    addToolbarLabel(categoryToolbar, categoryName + ":");
                }

                // Add items to the category toolbar
                for (unsigned int i = 0; i < system.GetAllTypesOf(typecategory).size(); i++)
                {
                    string type = system.GetAllTypesOf(typecategory)[i];
#ifdef GIFMOD_APP
                    if (typecategory == "Sources" && !gifmodui::IsGIFModSourceType(type))
                        continue;
#endif
                    QAction* action = new QAction(this);
                    toolbarObjectActions_.append(action);
                    action->setCheckable(false);
                    action->setObjectName(QString::fromStdString(type));
                    QIcon icon;

                    QString iconFileName = QString::fromStdString(system.GetModel(type)->IconFileName());
                    QString iconPath;

                    if (iconFileName.contains("/"))
                        iconPath = iconFileName;
                    else
                        iconPath = QString::fromStdString(RESOURCE_DIRECTORY + "/Icons/") + iconFileName;

                    if (!QFile::exists(iconPath))
                        LogError("Icon file '" + iconPath + "' was not found!");
                    else
                        icon.addFile(iconPath, QSize(), QIcon::Normal, QIcon::Off);

                    action->setIcon(icon);
                    action->setToolTip(QString::fromStdString(system.GetModel(type)->Description()));
                    action->setText(QString::fromStdString(type));

                    categoryToolbar->addAction(action);

                    if (typecategory == "Sources")
                        connect(action, SIGNAL(triggered()), this, SLOT(onaddsource()));
                    else if (typecategory == "Parameters")
                        connect(action, SIGNAL(triggered()), this, SLOT(onaddparameter()));
                    else if (typecategory == "Objective Functions")
                        connect(action, SIGNAL(triggered()), this, SLOT(onaddobjectivefunction()));
                    else if (typecategory == "Observations")
                        connect(action, SIGNAL(triggered()), this, SLOT(onaddobservation()));
                    else if (typecategory == "Constituents")
                        connect(action, SIGNAL(triggered()), this, SLOT(onaddconstituent()));
                    else if (typecategory == "Reactions")
                        connect(action, SIGNAL(triggered()), this, SLOT(onaddreaction()));
                    else if (typecategory == "Reaction Parameters")
                        connect(action, SIGNAL(triggered()), this, SLOT(onaddreactionparameter()));
                    else
                        connect(action, SIGNAL(triggered()), this, SLOT(onaddentity()));
                }
            }
        }
    }

    // Hide mainToolBar as it's not needed
    ui->mainToolBar->setVisible(false);
#ifdef GIFMOD_APP
    // GIFMod keeps one row of tools: blocks, connector, rain and evapotranspiration.
    // Water-quality and inverse-modeling objects are added from the Project Explorer.
    for (auto it = categoryToolbars_.begin(); it != categoryToolbars_.end(); ++it)
        it.value()->setVisible(it.key() == "Evapotranspiration");
    removeToolBarBreak(ui->LinksToolBar);
    removeToolBarBreak(ui->SourcesToolBar);
#endif

    return true;
}

int MainWindow::ObjectToolbarIconExtent() const
{
    // 20 is the size the Blocks/Links/Sources toolbars have always used.
    return toolbarIconSize == ToolbarIconSize::Large ? 32 : 20;
}

int MainWindow::GeneralToolbarIconExtent() const
{
    // 32 is what mainwindow.ui gives the vertical File/View toolbar.
    return toolbarIconSize == ToolbarIconSize::Large ? 48 : 32;
}

void MainWindow::ApplyToolbarIconSize()
{
    const int objectextent = ObjectToolbarIconExtent();
    for (QToolBar* toolbar : { ui->BlocksToolBar, ui->LinksToolBar, ui->SourcesToolBar })
        toolbar->setIconSize(QSize(objectextent, objectextent));
    // The per-category toolbars are created on the fly by BuildObjectsToolBar().
    for (QToolBar* toolbar : categoryToolbars_.values())
        toolbar->setIconSize(QSize(objectextent, objectextent));

    const int generalextent = GeneralToolbarIconExtent();
    ui->GeneraltoolBar->setIconSize(QSize(generalextent, generalextent));
}

void MainWindow::SetToolbarIconSize(ToolbarIconSize size)
{
    if (size == toolbarIconSize) return;
    toolbarIconSize = size;
    ApplyToolbarIconSize();
}

// Compact helper method:
void MainWindow::addToolbarLabel(QToolBar* toolbar, const QString& text)
{
    QLabel* label = new QLabel(text, this);
    label->setStyleSheet(
        "QLabel {"
        "    font-weight: bold;"
        "    color: #2196F3;"
        "    padding: 0 5px;"
        "    font-size: 9pt;"
        "}"
    );
    toolbar->addWidget(label);
    toolbar->addSeparator();
}

bool MainWindow::ReCreateObjectsMenu()
{
    // Same as in BuildObjectsToolBar: menu clear() does not own these actions.
    qDeleteAll(menuObjectActions_);
    menuObjectActions_.clear();

    ui->menuBlocks->clear();
    ui->menuLinks->clear();
    ui->menuChemistry->clear();
    ui->menuSources->clear();
    for (unsigned int i = 0; i < system.GetAllBlockTypes().size(); i++)
    {
        //qDebug() << QString::fromStdString(system.GetAllBlockTypes()[i]);
        QAction* action = new QAction(this);
        menuObjectActions_.append(action);
        action->setObjectName(QString::fromStdString(system.GetAllBlockTypes()[i]));
        action->setText(QString::fromStdString(system.GetModel(system.GetAllBlockTypes()[i])->Description()));
        QIcon icon;
        if (QString::fromStdString(system.GetModel(system.GetAllBlockTypes()[i])->IconFileName()).contains("/"))
        {
            if (!QFile::exists(QString::fromStdString(system.GetModel(system.GetAllBlockTypes()[i])->IconFileName())))
                LogError("Icon file '" + QString::fromStdString(system.GetModel(system.GetAllBlockTypes()[i])->IconFileName()) + "' was not found!");
            else
                icon.addFile(QString::fromStdString(system.GetModel(system.GetAllBlockTypes()[i])->IconFileName()), QSize(), QIcon::Normal, QIcon::Off);
        }
        else
        {

            if (!QFile::exists(QString::fromStdString(RESOURCE_DIRECTORY + "/Icons/" + system.GetModel(system.GetAllBlockTypes()[i])->IconFileName())))
                LogError("Icon file '" + QString::fromStdString(RESOURCE_DIRECTORY + "/Icons/" + system.GetModel(system.GetAllBlockTypes()[i])->IconFileName()) + "' was not found!");
            else
                icon.addFile(QString::fromStdString(RESOURCE_DIRECTORY + "/Icons/" + system.GetModel(system.GetAllBlockTypes()[i])->IconFileName()), QSize(), QIcon::Normal, QIcon::Off);

        }
        action->setIcon(icon);
        action->setToolTip(QString::fromStdString(system.GetModel(system.GetAllBlockTypes()[i])->Description()));
        ui->menuBlocks->addAction(action);
        connect(action, SIGNAL(triggered()), this, SLOT(onaddblock()));

    }

    if (system.GetAllCompositeTypes().size() > 0)
    {
        ui->menuBlocks->addSeparator();
        for (unsigned int i = 0; i < system.GetAllCompositeTypes().size(); i++)
        {
            string compositetype = system.GetAllCompositeTypes()[i];
            QAction* action = new QAction(this);
            menuObjectActions_.append(action);
            action->setObjectName(QString::fromStdString(compositetype));
            action->setText(QString::fromStdString(system.GetModel(compositetype)->Description()));
            QIcon icon;
            QString iconFileName = QString::fromStdString(system.GetModel(compositetype)->IconFileName());
            QString iconPath = iconFileName.contains("/") ? iconFileName
                             : QString::fromStdString(RESOURCE_DIRECTORY + "/Icons/") + iconFileName;
            if (!QFile::exists(iconPath))
                LogError("Icon file '" + iconPath + "' was not found!");
            else
                icon.addFile(iconPath, QSize(), QIcon::Normal, QIcon::Off);
            action->setIcon(icon);
            action->setToolTip(QString::fromStdString(system.GetModel(compositetype)->Description()));
            ui->menuBlocks->addAction(action);
            connect(action, SIGNAL(triggered()), this, SLOT(onaddcomposite()));
        }
    }

    for (unsigned int i = 0; i < system.GetAllLinkTypes().size(); i++)
    {
        //qDebug() << QString::fromStdString(system.GetAllLinkTypes()[i]);
        QAction* action = new QAction(this);
        menuObjectActions_.append(action);
        action->setCheckable(true);
        action->setObjectName(QString::fromStdString(system.GetAllLinkTypes()[i]));
        action->setText(QString::fromStdString(system.GetModel(system.GetAllLinkTypes()[i])->Description()));
        QIcon icon;
        if (QString::fromStdString(system.GetModel(system.GetAllLinkTypes()[i])->IconFileName()).contains("/"))
        {
            if (!QFile::exists(QString::fromStdString(system.GetModel(system.GetAllLinkTypes()[i])->IconFileName())))
                LogError("Icon file '" + QString::fromStdString(system.GetModel(system.GetAllLinkTypes()[i])->IconFileName()) + "' was not found!");
            else
                icon.addFile(QString::fromStdString(system.GetModel(system.GetAllLinkTypes()[i])->IconFileName()), QSize(), QIcon::Normal, QIcon::Off);
        }
        else
        {

            if (!QFile::exists(QString::fromStdString(RESOURCE_DIRECTORY + "/Icons/" + system.GetModel(system.GetAllLinkTypes()[i])->IconFileName())))
                LogError("Icon file '" + QString::fromStdString(RESOURCE_DIRECTORY + "/Icons/" + system.GetModel(system.GetAllLinkTypes()[i])->IconFileName()) + "' was not found!");
            else
                icon.addFile(QString::fromStdString(RESOURCE_DIRECTORY + "/Icons/" + system.GetModel(system.GetAllLinkTypes()[i])->IconFileName()), QSize(), QIcon::Normal, QIcon::Off);
        }
        action->setIcon(icon);
        action->setToolTip(QString::fromStdString(system.GetModel(system.GetAllLinkTypes()[i])->Description()));
        ui->menuLinks->addAction(action);
        connect(action, SIGNAL(triggered()), this, SLOT(onaddlink()));
    }

    for (unsigned int j = 0; j < system.QGetAllCategoryTypes().size(); j++)
    {
        string typecategory = system.QGetAllCategoryTypes()[j].toStdString();

        if (typecategory!="Blocks" && typecategory !="Connectors" && typecategory!="Settings")
            for (unsigned int i = 0; i < system.GetAllTypesOf(typecategory).size(); i++)
            {
                string type = system.GetAllTypesOf(typecategory)[i];
                QAction* action = new QAction(this);
                menuObjectActions_.append(action);
                action->setCheckable(false);
                action->setObjectName(QString::fromStdString(type));
                action->setText(QString::fromStdString(system.GetModel(type)->Description()));
                QIcon icon;

                icon.addFile(QString::fromStdString(RESOURCE_DIRECTORY + "/Icons/" + system.GetModel(type)->IconFileName()), QSize(), QIcon::Normal, QIcon::Off);
                if (QString::fromStdString(system.GetModel(type)->IconFileName()).contains("/"))
                {
                    if (!QFile::exists(QString::fromStdString(system.GetModel(type)->IconFileName())))
                        LogError("Icon file '" + QString::fromStdString(system.GetModel(type)->IconFileName()) + "' was not found!");
                    else
                        icon.addFile(QString::fromStdString(system.GetModel(type)->IconFileName()), QSize(), QIcon::Normal, QIcon::Off);
                }
                else
                {

                    if (!QFile::exists(QString::fromStdString(RESOURCE_DIRECTORY+"/Icons/" + system.GetModel(type)->IconFileName())))
                        LogError("Icon file '" + QString::fromStdString(RESOURCE_DIRECTORY+"/Icons/" + system.GetModel(type)->IconFileName()) + "' was not found!");
                    else
                        icon.addFile(QString::fromStdString(RESOURCE_DIRECTORY+"/Icons/" + system.GetModel(type)->IconFileName()), QSize(), QIcon::Normal, QIcon::Off);
                }


                action->setIcon(icon);
                action->setToolTip(QString::fromStdString(system.GetModel(type)->Description()));
                if (typecategory=="Sources")
                    ui->menuSources->addAction(action);
                else if (typecategory == "Constituents" || typecategory == "Reactions" || typecategory == "Reaction Parameters")
                    ui->menuChemistry->addAction(action);
                action->setText(QString::fromStdString(system.GetModel(type)->Description()));
                if (typecategory=="Sources")
                    connect(action, SIGNAL(triggered()), this, SLOT(onaddsource()));
                else if (typecategory == "Parameters")
                    connect(action, SIGNAL(triggered()), this, SLOT(onaddparameter()));
                else if (typecategory == "Objective Functions")
                    connect(action, SIGNAL(triggered()), this, SLOT(onaddobjectivefunction()));
                else if (typecategory == "Observations")
                    connect(action, SIGNAL(triggered()), this, SLOT(onaddobservation()));
                else if (typecategory == "Constituents")
                    connect(action, SIGNAL(triggered()), this, SLOT(onaddconstituent()));
                else if (typecategory == "Reactions")
                    connect(action, SIGNAL(triggered()), this, SLOT(onaddreaction()));
                else if (typecategory == "Reaction Parameters")
                    connect(action, SIGNAL(triggered()), this, SLOT(onaddreactionparameter()));
                else
                    connect(action, SIGNAL(triggered()), this, SLOT(onaddentity()));
            }

    }

    return true;
}


void MainWindow::onaddblock()
{

    QObject* obj = sender();
    Block block;
    //qDebug() << "Setting Quantities";
    if (!block.SetQuantities(system.GetMetaModel(),obj->objectName().toStdString()))
    {
        LogError(QString::fromStdString(block.lasterror()));
        return;
    }
    //qDebug() << "Quantities Set";

    block.SetType(obj->objectName().toStdString());
    string name = CreateNewName(obj->objectName().toStdString());
    block.SetName(name);
    //qDebug() << "Adding Block to the system";
    undoData.SetActiveSystem(&system);
    system.AddBlock(block);
    Node *node = new Node(dView,&system);
    //qDebug() << "Node Created!";
    dView->UpdateSceneRect();
    dView->repaint();
    //qDebug() << "DiagramView Repainted!";
    system.object(name)->AssignRandomPrimaryKey();
    system.AddAllConstituentRelateProperties(system.block(name));
    system.SetVariableParents();
    node->SetObject(system.object(name));
    RefreshTreeView();
    LogAddDelete("Block '" + QString::fromStdString(name) + "' was added!");
    undoData.AppendAfterActive(&system);
 }

void MainWindow::onaddcomposite()
{
    QObject* obj = sender();
    Composite composite;
    if (!composite.SetQuantities(system.GetMetaModel(),obj->objectName().toStdString()))
    {
        LogError(QString::fromStdString(composite.lasterror()));
        return;
    }

    composite.SetType(obj->objectName().toStdString());
    string name = CreateNewName(obj->objectName().toStdString());
    composite.SetName(name);
    undoData.SetActiveSystem(&system);
    system.AddComposite(composite);
    system.object(name)->AssignRandomPrimaryKey();

    if (!system.composite(name)->Instantiate(&system))
        LogAllSystemErrors();

    system.SetVariableParents();

    // Members and internal links appeared, so rebuild rather than adding one node.
    RecreateGraphicItemsFromSystem(false);
    dView->UpdateSceneRect();
    dView->repaint();
    RefreshTreeView();
    LogAddDelete("Composite '" + QString::fromStdString(name) + "' was added!");
    undoData.AppendAfterActive(&system);
}

void MainWindow::onungroupcomposite()
{
    QObject* obj = sender();
    QString name = obj->objectName();
    if (name=="" || system.composite(name.toStdString())==nullptr)
        return;

    // This slot fires from inside the composite node's context menu, and the
    // node keeps using itself after the menu closes (Node::contextMenuEvent).
    // Ungrouping rebuilds every graphic item, which would delete that node
    // under it, so wait until the menu and the node's event have returned.
    QTimer::singleShot(0, this, [this, name]()
    {
        if (system.composite(name.toStdString())==nullptr)
            return;
        undoData.SetActiveSystem(&system);
        if (!system.UngroupComposite(name.toStdString()))
        {
            LogAllSystemErrors();
            return;
        }
        system.SetVariableParents();
        PopulatePropertyTable(nullptr);
        RecreateGraphicItemsFromSystem(false);
        RefreshTreeView();
        LogAddDelete("Composite '" + name + "' was ungrouped!");
        undoData.AppendAfterActive(&system);
    });
}

void MainWindow::onaddlink()
{
    QAction* triggered = qobject_cast<QAction*>(sender());
    if (!triggered) return;
    const QString linktype = triggered->objectName();

    // Clicking the armed link type again puts the tool away.
    if (dView->getselectedconnectfeature() == linktype && triggered->isChecked() == false)
    {
        ClearLinkMode();
        return;
    }

    // Every other link tool has to come up, or two buttons look armed at once. The link
    // actions live on LinksToolBar and menuLinks - the old loop searched mainToolBar,
    // which is empty and hidden, so nothing was ever unchecked.
    foreach (QAction* action, ui->LinksToolBar->actions())
        action->setChecked(action->objectName() == linktype);
    foreach (QAction* action, ui->menuLinks->actions())
        action->setChecked(action->objectName() == linktype);
    triggered->setChecked(true);

    dView->setconnectfeature(linktype);
    // Arming the mode is what makes the cursor change and the first click start a link;
    // without it the button looked pressed while nothing was actually armed.
    dView->setMode(Operation_Modes::Draw_Connector);
    ShowStatusHint(tr("%1: click the source block, then the target block.  Esc cancels.")
                       .arg(linktype));
}

void MainWindow::ClearLinkMode()
{
    foreach (QAction* action, ui->LinksToolBar->actions())
        action->setChecked(false);
    foreach (QAction* action, ui->menuLinks->actions())
        action->setChecked(false);
    dView->setconnectfeature("");
    dView->setMode(Operation_Modes::NormalMode);
    statusBar()->clearMessage();
}

bool MainWindow::AddLink(const QString &LinkName, const QString &sourceblock, const QString &targetblock, const QString &type,  Edge* edge)
{
    Link link;
    if (!link.SetQuantities(system.GetMetaModel(),type.toStdString()))
    {
        LogError(QString::fromStdString(link.lasterror()));
        LogError(QString::fromStdString(system.lasterror()));
        //RecreateGraphicItemsFromSystem();
        return false;
    }
    undoData.AppendAfterActive(&system);
    link.SetType(type.toStdString());
    link.SetName(LinkName.toStdString());
    undoData.SetActiveSystem(&system);

    // The node the user dropped on may be a composite; resolve it to the member
    // its type exposes for this link type.
    string sourcename = sourceblock.toStdString();
    string targetname = targetblock.toStdString();
    if (Composite *sourcecomposite = system.composite(sourcename))
    {
        sourcename = sourcecomposite->ResolvePort(type.toStdString(), Expression::loc::source);
        if (sourcename == "")
        {
            QString msg = "A link of type '" + type + "' cannot start at '" + sourceblock + "'.";
            QMessageBox::question(this, "Link cannot attach to this component!", msg, QMessageBox::Ok);
            LogError(msg);
            return false;
        }
    }
    if (Composite *targetcomposite = system.composite(targetname))
    {
        targetname = targetcomposite->ResolvePort(type.toStdString(), Expression::loc::destination);
        if (targetname == "")
        {
            QString msg = "A link of type '" + type + "' cannot end at '" + targetblock + "'.";
            QMessageBox::question(this, "Link cannot attach to this component!", msg, QMessageBox::Ok);
            LogError(msg);
            return false;
        }
    }

    if (!system.AddLink(link, sourcename, targetname))
    {
        qDebug() << QString::fromStdString(system.lasterror());
        QMessageBox::question(this, "Link does not match the connected block!", QString::fromStdString(system.lasterror()), QMessageBox::Ok);
        LogError(QString::fromStdString(system.lasterror()));
        //RecreateGraphicItemsFromSystem();
        return false; 
    }
    // System::AddLink disambiguates a name that is already taken - which is the
    // normal case for a second link between the same pair of blocks, since both
    // get the same suggested "source - target" name - and writes the name the
    // link actually got back into `link`. Bind the edge to that one; looking it
    // up by the requested name would find the earlier namesake and rebind it.
    const QString actualname = QString::fromStdString(link.GetName());
    Object *newlink = system.object(actualname.toStdString());
    if (!newlink)
    {
        LogError("Link '" + actualname + "' could not be found after being created");
        return false;
    }
    newlink->AssignRandomPrimaryKey();
    edge->SetObject(newlink);
    foreach (QAction* action, ui->LinksToolBar->actions())
    {
        action->setChecked(false);
    }

    foreach (QAction* action, ui->menuLinks->actions())
    {
        action->setChecked(false);
    }
    RefreshTreeView();
    system.AddAllConstituentRelateProperties(system.link(actualname.toStdString()));
    system.SetVariableParents();

    LogAddDelete("Link '" + actualname + "' was added!");
    undoData.AppendAfterActive(&system);
    return true;
}


void MainWindow::onaddsource()
{
    QObject* obj = sender();
    Source source;
    source.SetQuantities(system.GetMetaModel(),obj->objectName().toStdString());
    source.SetType(obj->objectName().toStdString());
    string name = CreateNewName(obj->objectName().toStdString());
    source.SetName(name);
    undoData.AppendAfterActive(&system);
    system.AddSource(source);
    //qDebug() << "source added! " << obj->objectName();
    system.AddAllConstituentRelateProperties(system.source(name));
    RefreshTreeView();
    LogAddDelete("Source '" + QString::fromStdString(name) + "' was added!");
}

void MainWindow::onaddparameter()
{
    QObject* obj = sender();
    Parameter parameter;
    string name;
    string objectname;
    if (obj->objectName()!="")
    {   name = CreateNewName(obj->objectName().toStdString());
        objectname = obj->objectName().toStdString();
    }
    else
    {   name = CreateNewName("Parameter");
        objectname = "Parameter";
    }
    parameter.SetQuantities(system.GetMetaModel(),objectname);
    parameter.SetType(objectname);
    parameter.SetName(name);
    undoData.SetActiveSystem(&system);
    system.Parameters().Append(name,parameter);
    //qDebug() << "parameter added! " << obj->objectName();
    //system.object(name)->SetName(name);
    RefreshTreeView();
    LogAddDelete("Parameter '" + QString::fromStdString(name) + "' was added!");
    AddStatetoUndoData();
}

void MainWindow::onaddobjectivefunction()
{
    QObject* obj = sender();
    Objective_Function objective_function;

    string name;
    string objectname;
    if (obj->objectName()!="")
    {   name = CreateNewName(obj->objectName().toStdString());
        objectname = obj->objectName().toStdString();
    }
    else
    {
        name = CreateNewName("Objective Function");
        objectname = "Objective_Function";
    }

    objective_function.SetQuantities(system.GetMetaModel(),objectname);
    objective_function.SetType(objectname);

    objective_function.SetName(name);
    undoData.SetActiveSystem(&system);
    system.AppendObjectiveFunction(name,objective_function);
    //qDebug() << "objective function added! " << obj->objectName();
    //system.object(name)->SetName(name);
    RefreshTreeView();
    LogAddDelete("Objective Function '" + QString::fromStdString(name) + "' was added!");
    AddStatetoUndoData();

}

void MainWindow::onaddobservation()
{
    QObject* obj = sender();
    Observation observation;

    string name;
    string objectname;
    if (obj->objectName()!="")
    {   name = CreateNewName(obj->objectName().toStdString());
        objectname = obj->objectName().toStdString();
    }
    else
    {
        name = CreateNewName("Observation");
        objectname = "Observation";
    }

    observation.SetQuantities(system.GetMetaModel(),objectname);
    observation.SetType(objectname);

    observation.SetName(name);
    undoData.SetActiveSystem(&system);
    system.AddObservation(observation);
    //qDebug() << "observation added! " << obj->objectName();
    //system.object(name)->SetName(name);
    RefreshTreeView();
    LogAddDelete("Observation '" + QString::fromStdString(name) + "' was added!");
    AddStatetoUndoData();
}

void MainWindow::onaddconstituent()
{
    QObject* obj = sender();
    Constituent constituent;

    string name;
    string objectname;
    if (obj->objectName()!="")
    {   name = CreateNewName(obj->objectName().toStdString(),false);
        objectname = obj->objectName().toStdString();
    }
    else
    {
        name = CreateNewName("Constituent",false);
        objectname = "Constituent";
    }

    constituent.SetQuantities(system.GetMetaModel(),objectname);
    constituent.SetType(objectname);

    constituent.SetName(name);
    undoData.SetActiveSystem(&system);
    system.AddConstituent(constituent);
    //qDebug() << "Constituent added! " << obj->objectName();
    //system.object(name)->SetName(name);
    system.AddConstituentRelateProperties(system.constituent(name));
    RefreshTreeView();
    LogAddDelete("Constituent '" + QString::fromStdString(name) + "' was added!");
    AddStatetoUndoData();
}

void MainWindow::onaddreaction()
{
    QObject* obj = sender();
    Reaction reaction;

    string name;
    string objectname;
    if (obj->objectName()!="")
    {   name = CreateNewName(obj->objectName().toStdString());
        objectname = obj->objectName().toStdString();
    }
    else
    {
        name = CreateNewName("Reaction");
        objectname = "Reaction";
    }

    reaction.SetQuantities(system.GetMetaModel(),objectname);
    reaction.SetType(objectname);

    reaction.SetName(name);
    undoData.SetActiveSystem(&system);
    system.AddReaction(reaction);
    system.AddAllConstituentRelateProperties(system.reaction(name));
    system.AddConstituentRelateProperties(system.reaction(name));
    //qDebug() << "Reaction added! " << obj->objectName();
    //system.object(name)->SetName(name);
    RefreshTreeView();
    LogAddDelete("Reaction '" + QString::fromStdString(name) + "' was added!");
    AddStatetoUndoData();

}

void MainWindow::onaddreactionparameter()
{
    QObject* obj = sender();
    RxnParameter reactionparameter;

    string name;
    string objectname;
    if (obj->objectName()!="")
    {   name = CreateNewName(obj->objectName().toStdString(),false);
        objectname = obj->objectName().toStdString();
    }
    else
    {
        name = CreateNewName("Reaction Parameter",false);
        objectname = "ReactionParameter";
    }

    reactionparameter.SetQuantities(system.GetMetaModel(),objectname);
    reactionparameter.SetType(objectname);

    reactionparameter.SetName(name);
    undoData.SetActiveSystem(&system);
    system.AddReactionParameter(reactionparameter);
    system.AddConstituentRelateProperties(system.reactionparameter(name));
    //qDebug() << "Reaction Parameter added! " << obj->objectName();
    //system.object(name)->SetName(name);
    RefreshTreeView();
    LogAddDelete("Reaction '" + QString::fromStdString(name) + "' was added!");
    AddStatetoUndoData();
}


void MainWindow::onaddentity()
{
    //QObject* obj = sender();
    //counts[obj->objectName()] = counts[obj->objectName()] + 1;
    //qDebug() << "entity added! " << obj->objectName();
    //Entity* item = new Entity(obj->objectName(), obj->objectName() + QString::number(counts[obj->objectName()]), diagramview, QString::fromStdString(system.GetMetaModel()->GetItem(obj->objectName().toStdString())->CategoryType()));

}

void MainWindow::RefreshTreeView()
{
    // The tree is rebuilt from scratch below, so remember which branches were open and
    // what was selected; otherwise every object added collapses the whole browser.
    QStringList expandeditems;
    for (int i=0; i<ui->treeWidget->topLevelItemCount(); i++)
        CollectExpandedTreeItems(ui->treeWidget->topLevelItem(i), expandeditems);
    const QString currentitem = ui->treeWidget->currentItem()
                                    ? TreeItemPath(ui->treeWidget->currentItem()) : QString();

    Populate_TreeWidget();
    if (propmodel != nullptr)
        delete  propmodel;
    propmodel = nullptr;
    for (unsigned int i=0; i<system.SettingsCount(); i++)
    {
        QString TypeCategory = QString::fromStdString(system.Setting(i)->TypeCategory());
        QList<QTreeWidgetItem*> MatchedItems = ui->treeWidget->findItems(QString::fromStdString(system.Setting(i)->TypeCategory()),Qt::MatchExactly);
        if (MatchedItems.size()==0)
            qDebug() << "No category called '" + TypeCategory + "' was found!";
        else if (MatchedItems.size()>1)
            qDebug() << "More than one category called '" + TypeCategory + "' was found!";
        else {
            QTreeWidgetItem *treeitem = ui->treeWidget->findItems(TypeCategory,Qt::MatchExactly)[0];
            QTreeWidgetItem *treechlditem = new QTreeWidgetItem(treeitem);
            treechlditem->setData(0,Qt::UserRole,"child");
            treechlditem->setData(0,CustomRoleCodes::Role::TypeRole,TypeCategory);
            treechlditem->setText(0,QString::fromStdString(system.Setting(i)->GetName()));
            treeitem->addChild(treechlditem);
        }
    }

    // Composites appear as a single entry with their members nested beneath, so
    // member results stay reachable without cluttering the diagram.
    for (unsigned int i=0; i<system.CompositesCount(); i++)
    {
        QString TypeCategory = QString::fromStdString(system.composite(i)->TypeCategory());
        QList<QTreeWidgetItem*> MatchedItems = ui->treeWidget->findItems(TypeCategory,Qt::MatchExactly);
        if (MatchedItems.size()!=1)
        {
            qDebug() << "No unique category called '" + TypeCategory + "' was found!";
            continue;
        }
        QTreeWidgetItem *treeitem = MatchedItems[0];
        QTreeWidgetItem *compositeitem = new QTreeWidgetItem(treeitem);
        compositeitem->setData(0,Qt::UserRole,"child");
        compositeitem->setData(0,CustomRoleCodes::Role::TypeRole,TypeCategory);
        compositeitem->setText(0,QString::fromStdString(system.composite(i)->GetName()));
        treeitem->addChild(compositeitem);

        const vector<string> &members = system.composite(i)->MemberNames();
        for (unsigned int j=0; j<members.size(); j++)
        {
            QTreeWidgetItem *memberitem = new QTreeWidgetItem(compositeitem);
            memberitem->setData(0,Qt::UserRole,"child");
            memberitem->setData(0,CustomRoleCodes::Role::TypeRole,TypeCategory);
            memberitem->setText(0,QString::fromStdString(members[j]));
            compositeitem->addChild(memberitem);
        }
        const vector<string> &internallinks = system.composite(i)->InternalLinkNames();
        for (unsigned int j=0; j<internallinks.size(); j++)
        {
            QTreeWidgetItem *linkitem = new QTreeWidgetItem(compositeitem);
            linkitem->setData(0,Qt::UserRole,"child");
            linkitem->setData(0,CustomRoleCodes::Role::TypeRole,TypeCategory);
            linkitem->setText(0,QString::fromStdString(internallinks[j]));
            compositeitem->addChild(linkitem);
        }
    }

    for (unsigned int i=0; i<system.BlockCount(); i++)
    {
        // Members are listed under their composite, not at category level.
        if (system.OwnerComposite(system.block(i)->GetName()))
            continue;

        QString TypeCategory = QString::fromStdString(system.block(i)->TypeCategory());
        QList<QTreeWidgetItem*> MatchedItems = ui->treeWidget->findItems(QString::fromStdString(system.block(i)->TypeCategory()),Qt::MatchExactly);
        if (MatchedItems.size()==0)
            qDebug() << "No category called '" + TypeCategory + "' was found!";
        else if (MatchedItems.size()>1)
            qDebug() << "More than one category called '" + TypeCategory + "' was found!";
        else {
            QTreeWidgetItem *treeitem = ui->treeWidget->findItems(TypeCategory,Qt::MatchExactly)[0];
            QTreeWidgetItem *treechlditem = new QTreeWidgetItem(treeitem);
            treechlditem->setData(0,Qt::UserRole,"child");
            treechlditem->setData(0,CustomRoleCodes::Role::TypeRole,TypeCategory);
            treechlditem->setText(0,QString::fromStdString(system.block(i)->GetName()));
            treeitem->addChild(treechlditem);
        }
    }

    for (unsigned int i=0; i<system.LinksCount(); i++)
    {
        // Internal links are listed under their composite, not at category level.
        if (system.OwnerComposite(system.link(i)->GetName()))
            continue;

        QString TypeCategory = QString::fromStdString(system.link(i)->TypeCategory());
        QList<QTreeWidgetItem*> MatchedItems = ui->treeWidget->findItems(QString::fromStdString(system.link(i)->TypeCategory()),Qt::MatchExactly);
        if (MatchedItems.size()==0)
            qDebug() << "No category called '" + TypeCategory + "' was found!";
        else if (MatchedItems.size()>1)
            qDebug() << "More than one category called '" + TypeCategory + "' was found!";
        else {
            QTreeWidgetItem *treeitem = ui->treeWidget->findItems(TypeCategory,Qt::MatchExactly)[0];
            QTreeWidgetItem *treechlditem = new QTreeWidgetItem(treeitem);
            treechlditem->setData(0,Qt::UserRole,"child");
            treechlditem->setData(0,CustomRoleCodes::Role::TypeRole,TypeCategory);
            treechlditem->setText(0,QString::fromStdString(system.link(i)->GetName()));
            treeitem->addChild(treechlditem);
        }
    }

    for (unsigned int i=0; i<system.SourcesCount(); i++)
    {
        QString TypeCategory = QString::fromStdString(system.source(i)->TypeCategory());
        QList<QTreeWidgetItem*> MatchedItems = ui->treeWidget->findItems(QString::fromStdString(system.source(i)->TypeCategory()),Qt::MatchExactly);
        if (MatchedItems.size()==0)
            qDebug() << "No category called '" + TypeCategory + "' was found!";
        else if (MatchedItems.size()>1)
            qDebug() << "More than one category called '" + TypeCategory + "' was found!";
        else {
            QTreeWidgetItem *treeitem = ui->treeWidget->findItems(TypeCategory,Qt::MatchExactly)[0];

            QTreeWidgetItem *treechlditem = new QTreeWidgetItem(treeitem);
            treechlditem->setData(0,CustomRoleCodes::Role::TypeRole,TypeCategory);
            treechlditem->setData(0,Qt::UserRole,"child");
            treechlditem->setText(0,QString::fromStdString(system.source(i)->GetName()));
            treeitem->addChild(treechlditem);
        }
    }

    for (unsigned int i=0; i<system.ParametersCount(); i++)
    {
        QString TypeCategory = QString::fromStdString(system.Parameters()[i]->TypeCategory());
        QList<QTreeWidgetItem*> MatchedItems = ui->treeWidget->findItems(QString::fromStdString(system.Parameters()[i]->TypeCategory()),Qt::MatchExactly);
        if (MatchedItems.size()==0)
            qDebug() << "No category called '" + TypeCategory + "' was found!";
        else if (MatchedItems.size()>1)
            qDebug() << "More than one category called '" + TypeCategory + "' was found!";
        else {
            QTreeWidgetItem *treeitem = ui->treeWidget->findItems(TypeCategory,Qt::MatchExactly)[0];
            QTreeWidgetItem *treechlditem = new QTreeWidgetItem(treeitem);
            treechlditem->setData(0,Qt::UserRole,"child");
            treechlditem->setData(0,CustomRoleCodes::Role::TypeRole,TypeCategory);
            treechlditem->setText(0,QString::fromStdString(system.Parameters()[i]->GetName()));
            treeitem->addChild(treechlditem);
        }
    }

    for (unsigned int i=0; i<system.ObjectiveFunctionsCount(); i++)
    {
        QString TypeCategory = QString::fromStdString(system.ObjectiveFunctions()[i]->TypeCategory());
        QList<QTreeWidgetItem*> MatchedItems = ui->treeWidget->findItems(QString::fromStdString(system.ObjectiveFunctions()[i]->TypeCategory()),Qt::MatchExactly);
        if (MatchedItems.size()==0)
            qDebug() << "No category called '" + TypeCategory + "' was found!";
        else if (MatchedItems.size()>1)
            qDebug() << "More than one category called '" + TypeCategory + "' was found!";
        else {
            QTreeWidgetItem *treeitem = ui->treeWidget->findItems(TypeCategory,Qt::MatchExactly)[0];
            QTreeWidgetItem *treechlditem = new QTreeWidgetItem(treeitem);
            treechlditem->setData(0,CustomRoleCodes::Role::TypeRole,TypeCategory);
            treechlditem->setData(0,Qt::UserRole,"child");
            treechlditem->setText(0,QString::fromStdString(system.ObjectiveFunctions()[i]->GetName()));
            treeitem->addChild(treechlditem);
        }
    }

    for (unsigned int i=0; i<system.ObservationsCount(); i++)
    {
        QString TypeCategory = QString::fromStdString(system.observation(i)->TypeCategory());
        QList<QTreeWidgetItem*> MatchedItems = ui->treeWidget->findItems(QString::fromStdString(system.observation(i)->TypeCategory()),Qt::MatchExactly);
        if (MatchedItems.size()==0)
            qDebug() << "No category called '" + TypeCategory + "' was found!";
        else if (MatchedItems.size()>1)
            qDebug() << "More than one category called '" + TypeCategory + "' was found!";
        else {
            QTreeWidgetItem *treeitem = ui->treeWidget->findItems(TypeCategory,Qt::MatchExactly)[0];
            QTreeWidgetItem *treechlditem = new QTreeWidgetItem(treeitem);
            treechlditem->setData(0,CustomRoleCodes::Role::TypeRole,TypeCategory);
            treechlditem->setData(0,Qt::UserRole,"child");
            treechlditem->setText(0,QString::fromStdString(system.observation(i)->GetName()));
            treeitem->addChild(treechlditem);
        }
    }

    for (unsigned int i=0; i<system.ConstituentsCount(); i++)
    {
        QString TypeCategory = QString::fromStdString(system.constituent(i)->TypeCategory());
        QList<QTreeWidgetItem*> MatchedItems = ui->treeWidget->findItems(QString::fromStdString(system.constituent(i)->TypeCategory()),Qt::MatchExactly);
        if (MatchedItems.size()==0)
            qDebug() << "No category called '" + TypeCategory + "' was found!";
        else if (MatchedItems.size()>1)
            qDebug() << "More than one category called '" + TypeCategory + "' was found!";
        else {
            QTreeWidgetItem *treeitem = ui->treeWidget->findItems(TypeCategory,Qt::MatchExactly)[0];
            QTreeWidgetItem *treechlditem = new QTreeWidgetItem(treeitem);
            treechlditem->setData(0,CustomRoleCodes::Role::TypeRole,TypeCategory);
            treechlditem->setData(0,Qt::UserRole,"child");
            treechlditem->setText(0,QString::fromStdString(system.constituent(i)->GetName()));
            treeitem->addChild(treechlditem);
        }
    }

    for (unsigned int i=0; i<system.ReactionParametersCount(); i++)
    {
        QString TypeCategory = QString::fromStdString(system.reactionparameter(i)->TypeCategory());
        QList<QTreeWidgetItem*> MatchedItems = ui->treeWidget->findItems(QString::fromStdString(system.reactionparameter(i)->TypeCategory()),Qt::MatchExactly);
        if (MatchedItems.size()==0)
            qDebug() << "No category called '" + TypeCategory + "' was found!";
        else if (MatchedItems.size()>1)
            qDebug() << "More than one category called '" + TypeCategory + "' was found!";
        else {
            QTreeWidgetItem *treeitem = ui->treeWidget->findItems(TypeCategory,Qt::MatchExactly)[0];
            QTreeWidgetItem *treechlditem = new QTreeWidgetItem(treeitem);
            treechlditem->setData(0,CustomRoleCodes::Role::TypeRole,TypeCategory);
            treechlditem->setData(0,Qt::UserRole,"child");
            treechlditem->setText(0,QString::fromStdString(system.reactionparameter(i)->GetName()));
            treeitem->addChild(treechlditem);
        }
    }

    for (unsigned int i=0; i<system.ReactionsCount(); i++)
    {
        QString TypeCategory = QString::fromStdString(system.reaction(i)->TypeCategory());
        QList<QTreeWidgetItem*> MatchedItems = ui->treeWidget->findItems(QString::fromStdString(system.reaction(i)->TypeCategory()),Qt::MatchExactly);
        if (MatchedItems.size()==0)
            qDebug() << "No category called '" + TypeCategory + "' was found!";
        else if (MatchedItems.size()>1)
            qDebug() << "More than one category called '" + TypeCategory + "' was found!";
        else {
            QTreeWidgetItem *treeitem = ui->treeWidget->findItems(TypeCategory,Qt::MatchExactly)[0];
            QTreeWidgetItem *treechlditem = new QTreeWidgetItem(treeitem);
            treechlditem->setData(0,CustomRoleCodes::Role::TypeRole,TypeCategory);
            treechlditem->setData(0,Qt::UserRole,"child");
            treechlditem->setText(0,QString::fromStdString(system.reaction(i)->GetName()));
            treeitem->addChild(treechlditem);
        }
    }

#ifdef GIFMOD_APP
    gifmodui::ArrangeTree(ui->treeWidget);
#endif
    for (int i=0; i<ui->treeWidget->topLevelItemCount(); i++)
        RestoreTreeItemState(ui->treeWidget, ui->treeWidget->topLevelItem(i),
                             expandeditems, currentitem);
}

string MainWindow::CreateNewName(string type, bool allow_parathesis)
{
    int i=1;
    string newname; 
    if (allow_parathesis)
    {
        newname = type + " (" + aquiutils::numbertostring(i) + ")";
        while (system.object(newname) != nullptr)
        {
            newname = type + " (" + aquiutils::numbertostring(i++) + ")";
        }
    }
    else
    {
        newname = type + "_" + aquiutils::numbertostring(i);
        while (system.object(newname) != nullptr)
        {
            newname = type+ "_" + aquiutils::numbertostring(i++);
        }
    }
    return newname;

}

void MainWindow::preparetreeviewMenu(const QPoint &pos)
{
    menu = nullptr;
    QTreeWidget *tree = ui->treeWidget;

    QTreeWidgetItem *nd = tree->itemAt( pos );

    //qDebug()<<nd->data(0,Qt::UserRole);

    //qDebug()<<pos<<nd->text(0);

    if (nd->data(0,Qt::UserRole)=="main")
    {
        if (nd->text(0)=="Parameters" || nd->text(0)=="Objective Functions" || nd->text(0)=="Reactions" || nd->text(0)=="Reaction Parameters" || nd->text(0)=="Constituents" || nd->text(0)=="Observations")
        {
            menu = std::unique_ptr<QMenu>(new QMenu(this));
            QAction *AddAct = new QAction(QIcon(":/Resource/warning32.ico"), "Add " + nd->text(0), this);
            AddAct->setProperty("group",nd->text(0));
            AddAct->setStatusTip("Append " + nd->text(0));
            connect(AddAct, SIGNAL(triggered()), this, SLOT(onAddItemThroughTreeViewRightClick()));
            menu->addAction(AddAct);
            QPoint pt(pos);
        }
        if (nd->data(0,CustomRoleCodes::Role::TypeRole).toString() == "Objective Functions")
        {
            QMenu* results = menu->addMenu("Results");
            timeseriestobeshown = "Time Series";
            QAction* graphaction = results->addAction(timeseriestobeshown);
            QVariant v = QVariant::fromValue(timeseriestobeshown + ";" + QString::fromStdString(system.objectivefunction(nd->text(0).toStdString())->GetOutputItem()));
            graphaction->setData(v);
            //called_by_clicking_on_graphical_object = true;
            connect(graphaction, SIGNAL(triggered()), this, SLOT(showgraph()));
        }
        if (nd->data(0,CustomRoleCodes::Role::TypeRole).toString() == "Observations")
        {
            QMenu* results = menu->addMenu("Results");
            timeseriestobeshown = "Modeled vs Measured";
            QAction* graphaction = results->addAction(timeseriestobeshown);
            QVariant v = QVariant::fromValue(timeseriestobeshown + ";" + QString::fromStdString(system.observation(nd->text(0).toStdString())->GetOutputItem()));
            graphaction->setData(v);
            graphaction->setProperty("object",QString::fromStdString(system.observation(nd->text(0).toStdString())->GetName()));
            //called_by_clicking_on_graphical_object = true;
            connect(graphaction, SIGNAL(triggered()), this, SLOT(showgraph()));
        }
        if (nd->data(0, CustomRoleCodes::Role::TypeRole).toString() == "Sources")
        {
            menu = std::unique_ptr<QMenu>(new QMenu(this));
            timeseriestobeshown = "Precipitation";
            if (GetSystem()->source(nd->text(0).toStdString())->Variable("timeseries")!=nullptr)
            {
                if (GetSystem()->source(nd->text(0).toStdString())->Variable("timeseries")->GetTimeSeries()!=nullptr)
                {   QAction* graphaction = menu->addAction(timeseriestobeshown);
                    QVariant v = QVariant::fromValue(timeseriestobeshown + ";" + nd->text(0));
                    graphaction->setData(v);
                    //called_by_clicking_on_graphical_object = true;
                    connect(graphaction, SIGNAL(triggered()), this, SLOT(showgraph()));
                }
            }
        }
        
        if (menu)
            menu->exec( tree->mapToGlobal(pos) );

        return;

    }

    if (nd->data(0,Qt::UserRole)=="child")
    {
        QAction *DeleteAct = new QAction(QIcon(":/Resource/warning32.ico"), "Delete" , this);
        DeleteAct->setStatusTip("Delete");
        DeleteAct->setData(nd->text(0));
        connect(DeleteAct, SIGNAL(triggered()), this, SLOT(onDeleteItem()));
        QMenu menu(this);
        menu.addAction(DeleteAct);
        QMenu* results = menu.addMenu("Results");
        if (system.object(nd->text(0).toStdString())==nullptr)
        {
            RefreshTreeView();
            return;
        }
        for (unsigned int i = 0; i < system.object(nd->text(0).toStdString())->ItemswithOutput().size(); i++)
        {
            timeseriestobeshown = QString::fromStdString(system.object(nd->text(0).toStdString())->ItemswithOutput()[i]);
            QAction* graphaction = results->addAction(QString::fromStdString(system.object(nd->text(0).toStdString())->Variable(timeseriestobeshown.toStdString())->Description(true)));
            QVariant v = QVariant::fromValue(timeseriestobeshown + ";" + QString::fromStdString(system.object(nd->text(0).toStdString())->Variable(timeseriestobeshown.toStdString())->GetOutputItem()));
            graphaction->setData(v);
            //called_by_clicking_on_graphical_object = true;
            connect(graphaction, SIGNAL(triggered()), this, SLOT(showgraph()));
        }


        if (system.object(nd->text(0).toStdString())->GetType()=="Parameter")
        {
            QMenu* posterior_results = menu.addMenu("Posterior results");
            timeseriestobeshown = "distribution";
            if (system.parameter(nd->text(0).toStdString())->GetPosteriorDistribution().size()!=0)
            {
                QAction* graphaction = posterior_results->addAction("Distribution");
                QVariant v = QVariant::fromValue(timeseriestobeshown + ";" + QString::fromStdString(system.object(nd->text(0).toStdString())->GetName()));
                graphaction->setData(v);
                connect(graphaction, SIGNAL(triggered()), this, SLOT(showgraph()));
            }
            if (system.parameter(nd->text(0).toStdString())->GetMCMCSamples().size()!=0)
            {
                QAction* graphaction = posterior_results->addAction("Marcov Chain");
                QVariant v = QVariant::fromValue(timeseriestobeshown + ";" + QString::fromStdString(system.object(nd->text(0).toStdString())->GetName()));
                graphaction->setData(v);
                connect(graphaction, SIGNAL(triggered()), this, SLOT(showgraph()));
            }

        }

        if (system.object(nd->text(0).toStdString())->GetType()=="Observation")
        {
            QMenu* posterior_results = menu.addMenu("Posterior results");
            timeseriestobeshown = "posterior";
            if (system.observation(nd->text(0).toStdString())->Realizations().size()!=0)
            {
                QAction* graphaction = posterior_results->addAction("Realizations");
                QVariant v = QVariant::fromValue(timeseriestobeshown + ";" + QString::fromStdString(system.object(nd->text(0).toStdString())->GetName()));
                graphaction->setData(v);
                connect(graphaction, SIGNAL(triggered()), this, SLOT(showgraph()));
            }
            if (system.observation(nd->text(0).toStdString())->Percentile95().size()!=0)
            {
                QAction* graphaction = posterior_results->addAction("95 percent bracket");
                QVariant v = QVariant::fromValue(timeseriestobeshown + ";" + QString::fromStdString(system.object(nd->text(0).toStdString())->GetName()));
                graphaction->setData(v);
                connect(graphaction, SIGNAL(triggered()), this, SLOT(showgraph()));
            }

        }
        menu.exec( tree->mapToGlobal(pos) );
    }
}

void MainWindow::showgraph()
{
    QAction* act = qobject_cast<QAction*>(sender());
    QStringList keys = act->data().toString().split(";");
    QString key2 = keys[0];
    QString item = keys[1];
    /*if (key2 == "Precipitation")
    {
        if (GetSystem()->source(item.toStdString())->Variable("timeseries")->GetTimeSeries() != nullptr)
        {
#ifndef QCharts
            Plotter* plot = Plot(*GetSystem()->source(item.toStdString())->Variable("timeseries")->GetTimeSeries());
#else
            QPlotWindow* plot = Plot(*GetSystem()->source(item.toStdString())->Variable("timeseries")->GetTimeSeries());
#endif
            plot->SetYAxisTitle(act->text());
        }
    return;
    }*/
    if (key2 == "Modeled vs Measured")
    {
        QString object = act->property("object").toString();
        if (GetSystem()->observation(object.toStdString())->Variable("observed_data")->GetTimeSeries() != nullptr)
        {
            if (GetSystem()->GetOutputs().Contains(item.toStdString()))
            {
#ifndef QCharts
                Plotter* plot = Plot(GetSystem()->GetOutputs()[item.toStdString()],*GetSystem()->observation(object.toStdString())->Variable("observed_data")->GetTimeSeries());
#else
                QPlotWindow* plot = Plot(GetSystem()->GetOutputs()[item.toStdString()],*GetSystem()->observation(object.toStdString())->Variable("observed_data")->GetTimeSeries());
#endif
                plot->SetYAxisTitle(act->text());
            }
            else
            {
#ifndef QCharts
                Plotter* plot = Plot(GetSystem()->GetOutputs()[item.toStdString()],*GetSystem()->observation(object.toStdString())->Variable("observed_data")->GetTimeSeries());
#else
                QPlotWindow* plot = Plot(GetSystem()->GetOutputs()[item.toStdString()],*GetSystem()->observation(object.toStdString())->Variable("observed_data")->GetTimeSeries());
#endif

                plot->SetYAxisTitle(act->text());
            }
        }
        else if (GetSystem()->GetOutputs().Contains(item.toStdString()))
        {
#ifndef QCharts
            Plotter* plot = Plot(GetSystem()->GetOutputs()[item.toStdString()]);
#else
            QPlotWindow* plot = Plot(GetSystem()->GetOutputs()[item.toStdString()]);
#endif
            plot->SetYAxisTitle(act->text());
        }
    }
    else if (key2 == "distribution")
    {
        if (act->text()=="Distribution")
        {
#ifndef QCharts
            Plotter* plot = Plot(GetSystem()->parameter(item.toStdString())->GetPosteriorDistribution(),false);
#else
            QPlotWindow* plot = Plot(GetSystem()->parameter(item.toStdString())->GetPosteriorDistribution(),false);
#endif
            plot->AddData(GetSystem()->parameter(item.toStdString())->PriorDistribution());
            plot->SetYAxisTitle("Density");
            plot->SetXAxisTitle(item);
        }
        else if (act->text()=="Marcov Chain")
        {
#ifndef QCharts
            Plotter* plot = Plot(GetSystem()->parameter(item.toStdString())->GetMCMCSamples(),false);
#else
            QPlotWindow* plot = Plot(GetSystem()->parameter(item.toStdString())->GetMCMCSamples(),false);
#endif
            plot->SetYAxisTitle(item);
            plot->SetXAxisTitle("Sample");
        }
    }
    else if (key2 == "posterior")
    {
        if (act->text()=="Realizations")
        {
#ifndef QCharts
            Plotter* plot = Plot(GetSystem()->observation(item.toStdString())->Realizations());
#else
            QPlotWindow* plot = Plot(GetSystem()->observation(item.toStdString())->Realizations());
#endif
            plot->SetYAxisTitle(QString::fromStdString(GetSystem()->observation(item.toStdString())->GetName()));
            plot->SetLegend(false);
            plot->SetXAxisTitle("t");
        }
        else if (act->text()=="95 percent bracket")
        {
#ifndef QCharts
            Plotter* plot = Plot(GetSystem()->observation(item.toStdString())->Percentile95());
#else
            QPlotWindow* plot = Plot(GetSystem()->observation(item.toStdString())->Percentile95());
#endif

            qDebug()<<"Aadding axis titles";
            plot->SetYAxisTitle(QString::fromStdString(GetSystem()->observation(item.toStdString())->GetName()));
            plot->SetXAxisTitle("t");
        }
    }
    else
    {
        if (GetSystem()->GetOutputs()[item.toStdString()].size()==0)
        {
            QMessageBox::question(this, "Time Series is empty!", "The result for this quantity is empty!", QMessageBox::Ok);
            return;
        }

        // Parse the output name: ObjectName_PropertyName
        Quan* quan = nullptr;

        QStringList parts = item.split('_');

        // Try each possible split point (at least 1 part for object, 1 for property)
        for (int i = 1; i < parts.size(); i++)
        {
            QString objectName = parts.mid(0, i).join('_');
            QString quanName = parts.mid(i).join('_');

            qDebug() << "Trying split:";
            qDebug() << "  Object:" << objectName;
            qDebug() << "  Quantity:" << quanName;

            // Check if this object exists AND has this quantity
            if (GetSystem()->object(objectName.toStdString()))
            {
                if (GetSystem()->object(objectName.toStdString())->HasQuantity(quanName.toStdString()))
                {
                    quan = GetSystem()->object(objectName.toStdString())->Variable(quanName.toStdString());
                    qDebug() << "  ✓ Found valid object and property!";
                    break;  // Stop at first valid match
                }
            }
        }

        if (!quan)
        {
            qDebug() << "  No valid object/property combination found";
        }

#ifndef QCharts
        Plotter* plot = Plot(GetSystem()->GetOutputs()[item.toStdString()]);
#else
        QPlotWindow* plot;
        if (quan)
            plot = Plot(GetSystem()->GetOutputs()[item.toStdString()], quan);
        else
            plot = Plot(GetSystem()->GetOutputs()[item.toStdString()]);
#endif
        plot->SetYAxisTitle(act->text());
    }

}

void MainWindow::onDeleteItem()
{
    QAction* act = qobject_cast<QAction*>(sender());
    QString item = act->data().toString();
    undoData.SetActiveSystem(&system);
    dView->deleteselectednode(item);
    
}

void MainWindow::on_Undo()
{
    if (!undoData.CanUndo())
        return;
    system = *undoData.Undo();
    PopulatePropertyTable(nullptr);
    RecreateGraphicItemsFromSystem(false);
    RefreshTreeView();
    SetModified();
}

void MainWindow::on_Redo()
{
    if (!undoData.CanRedo())
        return;
    system = *undoData.Redo();
    PopulatePropertyTable(nullptr);
    RecreateGraphicItemsFromSystem(false);
    RefreshTreeView();
    SetModified();
}


void MainWindow::onTreeSelectionChanged(QTreeWidgetItem *current)
{
    //qDebug()<<current->data(0,Qt::UserRole);
    //qDebug()<< current->text(0);

    if (current->data(0,Qt::UserRole)=="child")
    {   if (system.object(current->text(0).toStdString())==nullptr)
        {
            RefreshTreeView();
            return;
        }
        PopulatePropertyTable(system.object(current->text(0).toStdString())->GetVars());
    }
}

bool MainWindow::StartTreeRename(QTreeWidgetItem *item)
{
    if (item == nullptr || item->data(0,Qt::UserRole) != "child")
        return false;
    const QString name = item->text(0);
    if (system.object(name.toStdString()) == nullptr)
        return false;
    // Composite members are named after their composite, and a composite's members
    // carry its name as a prefix, so neither can be renamed on its own here.
    if (system.composite(name.toStdString()) != nullptr || system.OwnerComposite(name.toStdString()) != nullptr)
    {
        ShowStatusHint("Composites and their members cannot be renamed from the Object Browser");
        return false;
    }
    // Setting the flag emits itemChanged, so do it before the item is marked as renaming.
    renamingTreeItem = nullptr;
    item->setFlags(item->flags() | Qt::ItemIsEditable);
    renamingTreeOldName = name;
    renamingTreeItem = item;
    ui->treeWidget->editItem(item, 0);
    return true;
}

void MainWindow::onTreeItemDoubleClicked(QTreeWidgetItem *item, int /*column*/)
{
    StartTreeRename(item);
}

void MainWindow::onTreeRenameShortcut()
{
    StartTreeRename(ui->treeWidget->currentItem());
}

void MainWindow::onTreeItemChanged(QTreeWidgetItem *item, int /*column*/)
{
    if (item == nullptr || item != renamingTreeItem)
        return;
    renamingTreeItem = nullptr;
    const QString oldname = renamingTreeOldName;
    const QString newname = item->text(0).trimmed();

    auto revert = [this, item, oldname]()
    {
        QSignalBlocker blocker(ui->treeWidget);
        item->setText(0, oldname);
        item->setFlags(item->flags() & ~Qt::ItemIsEditable);
    };

    if (newname == oldname)
    {
        revert();
        return;
    }
    if (newname.isEmpty())
    {
        revert();
        QMessageBox::warning(this, "Rename", "The name cannot be empty.");
        return;
    }
    if (system.object(newname.toStdString()) != nullptr)
    {
        revert();
        QMessageBox::warning(this, "Rename", "An object called '" + newname + "' already exists.");
        return;
    }
    Object *obj = system.object(oldname.toStdString());
    if (obj == nullptr || !obj->SetName(newname.toStdString(), true))
    {
        revert();
        QMessageBox::warning(this, "Rename", "'" + oldname + "' could not be renamed to '" + newname + "'.");
        return;
    }

    system.RenameObjectReferences(oldname.toStdString(), newname.toStdString());
    {
        QSignalBlocker blocker(ui->treeWidget);
        item->setText(0, newname);
        item->setFlags(item->flags() & ~Qt::ItemIsEditable);
    }
    // Refresh the property panel if it shows the renamed object, so its Name row matches.
    if (propmodel != nullptr && propmodel->GetQuanSet() == obj->GetVars())
        PopulatePropertyTable(obj->GetVars());
    if (dView != nullptr)
        dView->viewport()->update();
    AddStatetoUndoData();
    Log("'" + oldname + "' was renamed to '" + newname + "'");
}

void MainWindow::PopulatePropertyTable(QuanSet* quanset)
{
    if (propmodel != nullptr)
        delete  propmodel;
    if (quanset!=nullptr)
    {   propmodel = new PropModel(quanset,this,this);
        SetPropertyWindowTitle(QString::fromStdString(quanset->Parent()->GetName())+":"+QString::fromStdString(quanset->Description()));
        QString iconfilename;
        if (quanset->IconFileName()!="")
        {
            if (QString::fromStdString(quanset->IconFileName()).contains("/"))
            {
                if (!QFile::exists(QString::fromStdString(quanset->IconFileName())))
                    LogError("Icon file '" + QString::fromStdString(quanset->IconFileName()) + "' was not found!");
                else
                    iconfilename = QString::fromStdString(quanset->IconFileName());
            }
            else
            {
                if (!QFile::exists(QString::fromStdString(RESOURCE_DIRECTORY + "/Icons/" + quanset->IconFileName())))
                    LogError("Icon file '" + QString::fromStdString(RESOURCE_DIRECTORY + "/Icons/" + quanset->IconFileName() + "' was not found!"));
                else
                    iconfilename = QString::fromStdString(RESOURCE_DIRECTORY + "/Icons/" + quanset->IconFileName());
            }

            SetPropertyWindowIcon(iconfilename);
        }
        else
            SetPropertyWindowIcon("");
    }
    else
        propmodel = nullptr;
    PropertiesWidget->tableView()->setModel(propmodel);
}

void MainWindow::SetPropertyWindowIcon(const QString &iconfilename)
{
    PropertiesWidget->setIcon(iconfilename);
}

void MainWindow::Populate_General_ToolBar()
{
    //Normal Mode
    QAction* actionnormalmode = new QAction(this);
    actionnormalmode->setObjectName("Normal Mode");
    QIcon iconnormalmodel;

    iconnormalmodel.addFile(QString::fromStdString(RESOURCE_DIRECTORY+"/Icons/arrow_cursor.png"), QSize(), QIcon::Normal, QIcon::Off);
    actionnormalmode->setIcon(iconnormalmodel);
    ui->GeneraltoolBar->addAction(actionnormalmode);
    connect(actionnormalmode, SIGNAL(triggered()), this, SLOT(onnormalmode()));
    // Save //
    QAction* actionsave = new QAction(this);
    actionsave->setObjectName("Save");
    QIcon iconsave;

    iconsave.addFile(QString::fromStdString(RESOURCE_DIRECTORY+"/Icons/Save.png"), QSize(), QIcon::Normal, QIcon::Off);

    actionsave->setIcon(iconsave);
    ui->GeneraltoolBar->addAction(actionsave);
    actionsave->setText("Save");
    actionsave->setToolTip("Save");
    connect(actionsave, SIGNAL(triggered()), this, SLOT(onsave()));
    // Open //
    QAction* actionopen = new QAction(this);
    actionopen->setObjectName("Open");
    QIcon iconopen;

    iconopen.addFile(QString::fromStdString(RESOURCE_DIRECTORY+"/Icons/open.png"), QSize(), QIcon::Normal, QIcon::Off);
    actionopen->setIcon(iconopen);
    ui->GeneraltoolBar->addAction(actionopen);
    actionopen->setText("Open");
    actionopen->setToolTip("Open");
    connect(actionopen, SIGNAL(triggered()), this, SLOT(onopen()));
    // ZoomAll //
    QAction* actionzoomall = new QAction(this);
    actionzoomall->setObjectName("Zoom All");
    actionopen->setToolTip("Zoom All");
    QIcon iconzoomall;

    iconzoomall.addFile(QString::fromStdString(RESOURCE_DIRECTORY+"/Icons/Full_screen_view.png"), QSize(), QIcon::Normal, QIcon::Off);

    actionzoomall->setIcon(iconzoomall);
    ui->GeneraltoolBar->addAction(actionzoomall);
    actionzoomall->setText("Zoom Extends");
    actionzoomall->setToolTip("Zoom All");
    actionzoomall->setObjectName("Zoom All");
    connect(actionzoomall, SIGNAL(triggered()), this, SLOT(onzoomall()));
    // ZoomIn //
    QAction* actionzoomin = new QAction(this);
    actionzoomin->setObjectName("Zoom_In");
    QIcon iconzoomin;

    iconzoomin.addFile(QString::fromStdString(RESOURCE_DIRECTORY+"/Icons/zoom_in.png"), QSize(), QIcon::Normal, QIcon::Off);

    actionzoomin->setIcon(iconzoomin);
    ui->GeneraltoolBar->addAction(actionzoomin);
    actionzoomin->setText("Zoom In");
    actionzoomin->setToolTip("Zoom In");
    connect(actionzoomin, SIGNAL(triggered()), this, SLOT(onzoomin()));
    // ZoomOut //
    QAction* actionzoomout = new QAction(this);
    actionzoomall->setObjectName("Zoom_Out");
    QIcon iconzoomout;

    iconzoomout.addFile(QString::fromStdString(RESOURCE_DIRECTORY+"/Icons/zoom_out.png"), QSize(), QIcon::Normal, QIcon::Off);
    actionzoomout->setIcon(iconzoomout);
    ui->GeneraltoolBar->addAction(actionzoomout);
    actionzoomout->setText("Zoom Out");
    actionzoomout->setToolTip("Zoom Out");
    connect(actionzoomout, SIGNAL(triggered()), this, SLOT(onzoomout()));
    actionzoomwindow = new QAction(this);
    actionzoomwindow->setObjectName("Zoom Window");
    actionzoomwindow->setToolTip("Zoom Window");
    QIcon iconzoomwindow;

    iconzoomwindow.addFile(QString::fromStdString(RESOURCE_DIRECTORY+"/Icons/WindowZoom.png"), QSize(), QIcon::Normal, QIcon::Off);

    actionzoomwindow->setCheckable(true);
    actionzoomwindow->setIcon(iconzoomwindow);
    ui->GeneraltoolBar->addAction(actionzoomwindow);
    actionzoomwindow->setText("Zoom Window");
    connect(actionzoomwindow, SIGNAL(triggered()), this, SLOT(onzoomwindowtriggered()));
    QAction* seperator = new QAction(this);
    seperator->setSeparator(true);
    ui->GeneraltoolBar->addAction(seperator);



    // Pan //
    actionpan = new QAction(this);
    actionpan->setObjectName("Pan");
    actionpan->setToolTip("Pan");
    QIcon iconpan;

    iconpan.addFile(QString::fromStdString(RESOURCE_DIRECTORY+"/Icons/pan2.png"), QSize(), QIcon::Normal, QIcon::Off);

    actionpan->setCheckable(true);
    actionpan->setIcon(iconpan);
    ui->GeneraltoolBar->addAction(actionpan);
    actionpan->setText("Pan");
    connect(actionpan, SIGNAL(triggered()), this, SLOT(onpantriggered()));
    seperator->setSeparator(true);
    ui->GeneraltoolBar->addAction(seperator);


    // Run
    QIcon iconrun;

    iconrun.addFile(QString::fromStdString(RESOURCE_DIRECTORY+"/Icons/runmodel.png"), QSize(), QIcon::Normal, QIcon::Off);
    actionrun = new QAction(this);
    actionrun->setIcon(iconrun);
    ui->GeneraltoolBar->addAction(actionrun);
    actionrun->setText("Run Model");
    actionrun->setShortcut(QKeySequence(Qt::Key_F5));
    actionrun->setShortcutContext(Qt::ApplicationShortcut);
    actionrun->setToolTip("Run Model (F5)");
    actionrun->setObjectName("Run Model");
    connect(actionrun, SIGNAL(triggered()), this, SLOT(onrunmodel()));
    //optimize
    QIcon iconoptimize;

    iconoptimize.addFile(QString::fromStdString(RESOURCE_DIRECTORY+"/Icons/optimize.png"), QSize(), QIcon::Normal, QIcon::Off);

    QAction* actionoptimize = new QAction(this);
    actionoptimize->setIcon(iconoptimize);
    ui->GeneraltoolBar->addAction(actionoptimize);
    actionoptimize->setText("Optimize");
    actionoptimize->setToolTip("Optimize");
    connect(actionoptimize, SIGNAL(triggered()), this, SLOT(onoptimize()));
    //inverse run
    QIcon iconinverserun;

    iconinverserun.addFile(QString::fromStdString(RESOURCE_DIRECTORY+"/Icons/inverserun.png"), QSize(), QIcon::Normal, QIcon::Off);

    QAction* actioninverse = new QAction(this);
    actioninverse->setIcon(iconinverserun);
    ui->GeneraltoolBar->addAction(actioninverse);
    actioninverse->setText("Invese Run");
    actioninverse->setToolTip("Inverse Run");
    connect(actioninverse, SIGNAL(triggered()), this, SLOT(oninverserun()));
    //mcmc

    QIcon iconmcmc;
    iconmcmc.addFile(QString::fromStdString(RESOURCE_DIRECTORY+"/Icons/MCMC.png"), QSize(), QIcon::Normal, QIcon::Off);

    QAction* actionmcmc = new QAction(this);
    actionmcmc->setIcon(iconmcmc);
    ui->GeneraltoolBar->addAction(actionmcmc);
    actionmcmc->setText("MCMC parameter estimation");
    actionmcmc->setToolTip("MCMC parameter estimation");
    connect(actionmcmc, SIGNAL(triggered()), this, SLOT(onmcmc()));

    // Levenberg-Marquardt. A gradient method, so it starts from the parameters'
    // current values and running it after an Inverse Run automatically continues
    // from that result. The icon shows a descent path stepping into a contour
    // basin, which is what separates it at a glance from the gear (GA) and the
    // dice (MCMC) sitting beside it in this toolbar.
    // A missing icon file leaves an icon-only toolbar button blank, so fall back
    // to the inverse-run icon rather than showing nothing at all.
    QIcon iconlm;
    QString lmiconpath = QString::fromStdString(RESOURCE_DIRECTORY+"/Icons/LM.png");
    if (!QFileInfo::exists(lmiconpath))
        lmiconpath = QString::fromStdString(RESOURCE_DIRECTORY+"/Icons/inverserun.png");
    iconlm.addFile(lmiconpath, QSize(), QIcon::Normal, QIcon::Off);

    QAction* actionlm = new QAction(this);
    actionlm->setIcon(iconlm);
    ui->GeneraltoolBar->addAction(actionlm);
    actionlm->setText("Levenberg-Marquardt calibration");
    actionlm->setToolTip("Levenberg-Marquardt calibration (local; refines the current parameter values and reports their uncertainty)");
    connect(actionlm, SIGNAL(triggered()), this, SLOT(onlevenbergmarquardt()));

    QIcon iconviz;
    iconviz.addFile(QString::fromStdString(RESOURCE_DIRECTORY+"/Icons/Visualize.png"), QSize(), QIcon::Normal, QIcon::Off);

    actionviz = new QAction(this);
    actionviz->setIcon(iconviz);
    ui->GeneraltoolBar->addAction(actionviz);
    actionviz->setText("Visualize");
    actionviz->setToolTip("Visualize results");
    connect(actionviz, SIGNAL(triggered()), this, SLOT(onVisualize()));
    actionviz->setEnabled(false);
}

void MainWindow::onzoomin()
{
    dView->scaleView(1.25);
}

void MainWindow::onzoomout()
{
    dView->scaleView(1 / 1.25);
}

void MainWindow::onzoomall(bool openornew)
{
    QRectF newRect = dView->MainGraphicsScene->itemsBoundingRect();
    float width = float(newRect.width());
    float height = float(newRect.height());
    float scale = float(1.1);
    newRect.setLeft(newRect.left() - float(scale - 1) / 2 * float(width));
    newRect.setTop(newRect.top() - (scale - 1) / 2 * height);
    newRect.setWidth(qreal(width * scale));
    newRect.setHeight(qreal(height * scale));
    //qDebug()<<newRect;
    if (width>dView->MainGraphicsScene->sceneRect().width() || height>dView->MainGraphicsScene->sceneRect().height() || openornew )
        dView->MainGraphicsScene->setSceneRect(newRect);
    dView->fitInView(newRect,Qt::KeepAspectRatio);
}

void MainWindow::onabout()
{
    AboutDialog* abtdlg = new AboutDialog(this);
#ifdef GIFMOD_APP
    gifmodui::ConfigureAbout(abtdlg, QString(openhydroqual_version));
    for (unsigned int i=0; i<addedtemplatefilenames.size(); i++)
        abtdlg->AppendText(QString::fromStdString("    ") + QString::fromStdString(addedtemplatefilenames[i]));
    abtdlg->show();
    return;
#endif
    
	abtdlg->SetVersion(QString(openhydroqual_version));
    abtdlg->SetLastModified(QString(last_modified));
    
    abtdlg->AppendText("Plugins added:");
    for (unsigned int i=0; i<addedtemplatefilenames.size(); i++)
        abtdlg->AppendText(QString::fromStdString("    ") + QString::fromStdString(addedtemplatefilenames[i]));
    abtdlg->show();
}

void MainWindow::onpantriggered()
{
    if (actionpan->isChecked())
    {
        dView->setMode(Operation_Modes::Pan);
    }
    else
    {
        dView->setMode(Operation_Modes::NormalMode);
    }


    dView->setModeCursor();
}

void MainWindow::onzoomwindowtriggered()
{
    if (actionzoomwindow->isChecked())
    {
        dView->setMode(Operation_Modes::ZoomWindow);
    }
    else
    {
        dView->setMode(Operation_Modes::NormalMode);
    }

    dView->setModeCursor();
}

void MainWindow::onsaveas()
{
    QString fileName = QFileDialog::getSaveFileName(this,
            tr("Save As"), workingfolder,
#ifdef GIFMOD_APP
            tr("GIFMod files (*.GIFM);; OpenHydroQual files (*.ohq)"),nullptr,QFileDialog::DontUseNativeDialog);
#else
            tr("OpenHydroQual files (*.ohq)"),nullptr,QFileDialog::DontUseNativeDialog);
#endif
    qDebug() << workingfolder;
#ifdef GIFMOD_APP
    if (fileName!="" && (QFileInfo(fileName).suffix().compare("gifm", Qt::CaseInsensitive) == 0 || !fileName.contains(".")))
    {
        if (!fileName.contains(".")) fileName += ".GIFM";
        if (SaveLegacyModel(fileName))
        {
            workingfolder = QFileInfo(fileName).canonicalPath();
            SetFileName(fileName);
            SetModified(false);
            addToRecentFiles(fileName,true);
        }
        return;
    }
#endif
    if (fileName!="")
    {
        //qDebug() << fileName.split('.');

        if (!fileName.contains("."))
            fileName = fileName + ".ohq";
        else if (fileName.split('.')[fileName.split('.').size()-1]!="ohq" )
        {
            fileName = fileName + ".ohq";
        }
        system.SavetoScriptFile(fileName.toStdString(),maintemplatefilename, addedtemplatefilenames);

        workingfolder = QFileInfo(fileName).canonicalPath();
        SetFileName(fileName);
        SetModified(false);
        addToRecentFiles(fileName,true);
    }

}

void MainWindow::onsaveasJson()
{
    QString fileName = QFileDialog::getSaveFileName(this,
                                                    tr("Save As"), workingfolder,
                                                    tr("Json files (*.json)"),nullptr,QFileDialog::DontUseNativeDialog);
    qDebug() << workingfolder;
    if (fileName!="")
    {
        //qDebug() << fileName.split('.');

        if (!fileName.contains("."))
            fileName = fileName + ".json";
        else if (fileName.split('.')[fileName.split('.').size()-1]!="json" )
        {
            fileName = fileName + ".json";
        }
        system.SavetoJson(fileName.toStdString(), addedtemplatefilenames, false);

    }
}
void MainWindow::onloadJson()
{
    if (!MaybeSaveChanges())
        return;

    QString fileName = QFileDialog::getOpenFileName(this,
                                                    tr("Open"), workingfolder,
                                                    tr("Json files (*.json);; All files (*.*)"),nullptr,QFileDialog::DontUseNativeDialog);

    // Nothing was picked, so the current model must be left exactly as it is.
    if (fileName=="")
        return;

    system.clear();
    system.SetWorkingFolder(QFileInfo(fileName).canonicalPath().toStdString()+"/");
    //qDebug() <<"Working Folder: " << QString::fromStdString(system.GetWorkingFolder());
    QFile file(fileName);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QMessageBox::critical(nullptr,
                              "Error opening file",
                              "Could not open JSON file:\n" + fileName);
        return;
    }

    QByteArray jsonData = file.readAll();
    file.close();

    QJsonParseError parseError;
    QJsonDocument doc = QJsonDocument::fromJson(jsonData, &parseError);

    if (parseError.error != QJsonParseError::NoError) {
        QMessageBox::critical(nullptr,
                              "JSON Parse Error",
                              "Failed to parse JSON file:\n" + fileName +
                                  "\nError: " + parseError.errorString());
        return; // return empty
    }
    system.LoadfromJson(doc);
    SetFileName("");

    addedtemplatefilenames = system.addedtemplates;
    PopulatePropertyTable(nullptr);
    dView->DeleteAllItems();
    RecreateGraphicItemsFromSystem();
    RefreshTreeView();
    BuildObjectsToolBar();
    ReCreateObjectsMenu();
    LogAllSystemErrors();
    undoData = UndoData(this);
    undoData.AppendtoLast(&system);
    if (undoData.active==0) InactivateUndo();
    if (undoData.active==undoData.Systems.size()-1) InactivateRedo();
    SetModified(false);
    ui->actionVisualize->setEnabled(false);
    actionviz->setEnabled(false);
}

void MainWindow::onexporttosvg()
{
    QString fileName = QFileDialog::getSaveFileName(this,
            tr("Save"), workingfolder,
            tr("svg files (*.svg)"),nullptr,QFileDialog::DontUseNativeDialog);
    QString svgfileName;
    if (fileName!="")
    {
        //qDebug() << fileName.split('.');

        if (!fileName.contains("."))
            svgfileName = fileName + ".svg";
        else if (fileName.split('.')[fileName.split('.').size()-1]!="svg" )
        {
            svgfileName = fileName + ".svg";
        }
        else
            svgfileName = fileName;
        saveSceneToSvg(svgfileName);
    }

}

#ifdef GIFMOD_APP
bool MainWindow::SaveLegacyModel(const QString &fileName)
{
    QStringList notes;
    QString error;
    if (!gifmodui::SaveLegacy(&system, fileName, QString::fromStdString(RESOURCE_DIRECTORY), &notes, &error))
    {
        LogError(error);
        QMessageBox::warning(this, "GIFMod", error);
        return false;
    }
    for (const QString &n : notes)
        Log(n);
    Log("Saved '" + fileName + "'");
    return true;
}

bool MainWindow::ExportOhqModel(const QString &fileName)
{
    QStringList notes;
    QString error;
    QStringList written;
    if (!gifmodui::ExportOhqExperiments(&system, fileName, QString::fromStdString(RESOURCE_DIRECTORY), &notes, &error, &written))
    {
        LogError(error);
        QMessageBox::warning(this, "GIFMod", error);
        return false;
    }
    for (const QString &n : notes)
        Log(n);
    for (const QString &w : written)
        Log("Exported OpenHydroQual model '" + w + "'");
    lastExported = written;
    return true;
}

void MainWindow::ShowExperimentValues(bool modified)
{
    // Switching experiments is not an edit: start a fresh undo history so an
    // undo cannot bring back another experiment's values.
    PopulatePropertyTable(nullptr);
    RefreshTreeView();
    undoData = UndoData(this);
    undoData.AppendtoLast(&system);
    InactivateUndo();
    InactivateRedo();
    if (modified) SetModified();
}
#endif

void MainWindow::onsave()
{

#ifdef GIFMOD_APP
    if (QFileInfo(filename).suffix().compare("gifm", Qt::CaseInsensitive) == 0)
    {
        if (SaveLegacyModel(filename))
        {
            SetModified(false);
            addToRecentFiles(filename,true);
        }
        return;
    }
#endif
    if (filename!="" && filename!="unnamed.ohq")
    {   system.SavetoScriptFile(filename.toStdString(),maintemplatefilename, addedtemplatefilenames);
        SetModified(false);
        addToRecentFiles(filename,true);
    }
    else
        onsaveas();

}

void MainWindow::onnormalmode()
{
    foreach (QAction* action, ui->mainToolBar->actions())
        action->setChecked(false);

    dView->setMode(Operation_Modes::NormalMode);

}


void MainWindow::onopen()
{
    if (!MaybeSaveChanges())
        return;

    QString fileName = QFileDialog::getOpenFileName(this,
            tr("Open"), workingfolder,
            
#ifdef GIFMOD_APP
            tr("GIFMod models (*.GIFM *.gifm *.ohq);; Legacy GIFMod files (*.GIFM *.gifm);; OpenHydroQual files (*.ohq);; All files (*.*)"),nullptr,QFileDialog::DontUseNativeDialog);
#else
            tr("OpenHydroQual files (*.ohq);; All files (*.*)"),nullptr,QFileDialog::DontUseNativeDialog);
#endif

    // Nothing was picked, so the current model must be left exactly as it is.
    if (fileName=="")
        return;

    ResetSystem();
    Script scr(fileName.toStdString(),&system);
    system.clear();
    system.SetWorkingFolder(QFileInfo(fileName).canonicalPath().toStdString()+"/");
    qDebug() <<"Working Folder: " << QString::fromStdString(system.GetWorkingFolder());
    system.CreateFromScript(scr,entitiesfilename);
    workingfolder = QFileInfo(fileName).canonicalPath();
    SetFileName(fileName);
    qDebug() <<"Main Working Folder: " << workingfolder;
    addToRecentFiles(fileName,true);

    addedtemplatefilenames = system.addedtemplates;
    PopulatePropertyTable(nullptr);
    dView->DeleteAllItems();
    RecreateGraphicItemsFromSystem();
    RefreshTreeView();
    BuildObjectsToolBar();
    ReCreateObjectsMenu();
    LogAllSystemErrors();
    undoData = UndoData(this);
    undoData.AppendtoLast(&system);
    if (undoData.active==0) InactivateUndo();
    if (undoData.active==undoData.Systems.size()-1) InactivateRedo();
    SetModified(false);
    ui->actionVisualize->setEnabled(false);
    actionviz->setEnabled(false);

}


void MainWindow::oncomponentdescriptions()
{
    MetaModel* metamodel = system.GetMetaModel();
    MetaModelHelpDialog *componentdescriptiondialog = new MetaModelHelpDialog(metamodel, resource_directory, this);
    componentdescriptiondialog->setAttribute(Qt::WA_DeleteOnClose);
    componentdescriptiondialog->show();
}

void MainWindow::onnewproject()
{
    if (!MaybeSaveChanges())
        return;

    ResetSystem();
#ifdef GIFMOD_APP
    gifmodui::SetLegacySource(QString(), QString());
    gifmodui::Experiments::instance().Reset();
#endif
    QString fileName = "unnamed.ohq";
    SetFileName(fileName);
    PopulatePropertyTable(nullptr);
    dView->DeleteAllItems();
    RecreateGraphicItemsFromSystem();
    RefreshTreeView();
    BuildObjectsToolBar();
    ReCreateObjectsMenu();
    LogAllSystemErrors();
    undoData = UndoData(this);
    undoData.AppendtoLast(&system);
    if (undoData.active==0) InactivateUndo();
    if (undoData.active==undoData.Systems.size()-1) InactivateRedo();
    SetModified(false);
    ui->actionVisualize->setEnabled(false);
    actionviz->setEnabled(false);
}

bool MainWindow::LoadModel(QString fileName)
{
    if (!MaybeSaveChanges())
        return false;

    bool success = true;
#ifdef GIFMOD_APP
    // Legacy GIFMod model: import it into an OHQ script first.
    QString legacyfile;
    if (QFileInfo(fileName).suffix().compare("gifm", Qt::CaseInsensitive) == 0)
    {
        QStringList notes;
        QString error;
        const QString script = gifmodui::ImportLegacy(fileName, QString::fromStdString(RESOURCE_DIRECTORY), &notes, &error);
        for (const QString &n : notes)
            Log(n);
        if (script.isEmpty())
        {
            LogError(error);
            QMessageBox::warning(this, "GIFMod", error);
            return false;
        }
        legacyfile = fileName;
        fileName = script;
    }
#endif
    if (fileName!="")
    {
        Script scr(fileName.toStdString(),&system);
        ResetSystem();
        workingfolder = QFileInfo(fileName).canonicalPath();
        qDebug()<<"Main window path: " << workingfolder;
        system.SetWorkingFolder(workingfolder.toStdString()+"/");
        qDebug()<<"System path: " << QString::fromStdString(system.GetWorkingFolder());
        system.CreateFromScript(scr,entitiesfilename);

        SetFileName(fileName);
        addToRecentFiles(fileName,true);
#ifdef GIFMOD_APP
        if (!legacyfile.isEmpty())
        {   // Saving writes the .GIFM back (gifmodui::SaveLegacy).
            addToRecentFiles(legacyfile,true);
            SetFileName(legacyfile);
            workingfolder = QFileInfo(legacyfile).canonicalPath();
            QString experr;
            if (!gifmodui::Experiments::instance().Load(legacyfile, QString::fromStdString(RESOURCE_DIRECTORY), &system, &experr))
                LogError("Experiments: " + experr);
            else if (gifmodui::Experiments::instance().Names().size() > 1)
                Log("Experiments: " + gifmodui::Experiments::instance().Names().join(", "));
        }
        else
        {
            gifmodui::SetLegacySource(QString(), QString());
            gifmodui::Experiments::instance().Reset();
        }
#endif
        addedtemplatefilenames = system.addedtemplates;
        PopulatePropertyTable(nullptr);
        RecreateGraphicItemsFromSystem();
        RefreshTreeView();
        BuildObjectsToolBar();
        ReCreateObjectsMenu();
        LogAllSystemErrors();
        SetModified(false);
        return success;
    }
    else
        return  false;


}


void MainWindow::LogAllSystemErrors(ErrorHandler *errs)
{
    if (errs==nullptr)
    {   for (int i=0; i<system.GetErrorHandler()->Count(); i++)
            LogError(QString::fromStdString(system.GetErrorHandler()->at(i)->description));
        system.GetErrorHandler()->clear();
    }
    else
        for (int i=0; i<errs->Count(); i++)
             LogError(QString::fromStdString(errs->at(i)->description));

}

QString MainWindow::NodeNameFor(const std::string &objectname)
{
    if (Composite *owner = system.OwnerComposite(objectname))
        return QString::fromStdString(owner->GetName());
    return QString::fromStdString(objectname);
}

void MainWindow::RecreateGraphicItemsFromSystem(bool zoom_all)
{
    dView->DeleteAllItems();

    // A composite is drawn as a single node; its members and the links between
    // them are never drawn.
    for (unsigned int i=0; i<system.CompositesCount(); i++)
    {
        Node *node = new Node(dView,&system);
        system.composite(i)->AssignRandomPrimaryKey();
        node->SetObject(system.composite(i));
        node->setX(system.composite(i)->GetVal("x"));
        node->setY(system.composite(i)->GetVal("y"));
        node->setWidth(system.composite(i)->GetVal("_width"));
        node->setHeight(system.composite(i)->GetVal("_height"));
    }

    for (unsigned int i=0; i<system.BlockCount(); i++)
    {
        if (system.OwnerComposite(system.block(i)->GetName()))
            continue;

        Node *node = new Node(dView,&system);
        system.block(i)->AssignRandomPrimaryKey();
        node->SetObject(system.block(i));
        node->setX(system.block(i)->GetVal("x"));
        node->setY(system.block(i)->GetVal("y"));
        node->setWidth(system.block(i)->GetVal("_width"));
        node->setHeight(system.block(i)->GetVal("_height"));

    }
    for (unsigned int i=0; i<system.LinksCount(); i++)
    {
        if (system.OwnerComposite(system.link(i)->GetName()))
            continue;

        Node *s_node = dView->node(NodeNameFor(system.block(system.link(i)->s_Block_No())->GetName()));
        Node *e_node = dView->node(NodeNameFor(system.block(system.link(i)->e_Block_No())->GetName()));
        if (s_node && e_node)
        {
            Edge *edge = new Edge(s_node,e_node,dView );
            system.link(i)->AssignRandomPrimaryKey();
            edge->SetObject(system.link(i));
        }
    }
    dView->repaint();
    if (zoom_all)
        onzoomall(true);
}

void MainWindow::SetPropertyWindowTitle(const QString &title)
{
    PropertiesWidget->SetTitleText(title);
}

void MainWindow::onrunmodel()
{
    // Running saves the model first and can take a long time, so make sure it was not
    // triggered by accident - F5 is easy to hit by mistake.
    const QString shownname = filename.trimmed().isEmpty() ? QString("unnamed.ohq")
                                                           : QFileInfo(filename).fileName();
    if (QMessageBox::question(this, "OpenHydroQual",
                              tr("Run the model '%1'?\n\nThe model will be saved before the run starts.").arg(shownname),
                              QMessageBox::Yes | QMessageBox::Cancel,
                              QMessageBox::Yes) != QMessageBox::Yes)
        return;

    onsave();
    actionrun->setEnabled(false);
    ErrorHandler errs = system.VerifyAllQuantities();
    if (errs.Count()!=0)
    {
        LogAllSystemErrors(&errs);
        QMessageBox::question(this, "Errors!", "There are errors in the values assigned to some of the variables. Check the log window for more details.", QMessageBox::Ok);
        actionrun->setEnabled(true);
        return;
    }
    System copiedsystem(system);
    copiedsystem.SetSystemSettings();
#ifdef GIFMOD_APP
    {
        const auto &ex = gifmodui::Experiments::instance();
        if (ex.Names().size() > 1)
            Log("Running " + (ex.IsAll() ? ex.Names().first() + " (shown under All experiments)" : ex.Current()));
    }
    for (const QString &note : gifmodui::PrepareForRun(&copiedsystem))
        Log(note);
#endif
    qDebug()<<"Working folder: " << workingfolder;
    if (copiedsystem.GetSolverSettings().write_solution_details)
        copiedsystem.SetSolutionLogger(workingfolder.toStdString() + "/solution_details.txt");
    CreateProgressWindow();
	rtw->setWindowTitle("Running Model");
    rtw->SetStatus("Running Model");
    rtw->SetPrimaryChartXAxisTitle("Time");
    rtw->SetPrimaryChartYAxisTitle("Time-step size");
	rtw->SetPrimaryChartTitle("Time-step size vs Time");
    rtw->show();
    copiedsystem.SetProgressWindow(rtw);
    copiedsystem.WriteOutPuts();
    //copiedsystem.SaveFullStateTo(workingfolder + "/statefull_presolve.json");
    copiedsystem.Solve(true);
    rtw->AppendLog("Saving outputs in '" + workingfolder + "'");
    qDebug()<<"Working folder" << workingfolder;
    QCoreApplication::processEvents();
    if (copiedsystem.OutputFileName() != "")
    {
        rtw->AppendLog(std::string("Writing all outputs ... "));
        if (QString::fromStdString(copiedsystem.OutputFileName()).contains("/") || QString::fromStdString(copiedsystem.OutputFileName()).contains("\\"))
            if (copiedsystem.WriteIntermittently())
                copiedsystem.GetOutputs().appendtofile(copiedsystem.OutputFileName(),true);
            else
                copiedsystem.GetOutputs().write(copiedsystem.OutputFileName());
        else
            if (copiedsystem.WriteIntermittently())
                copiedsystem.GetOutputs().appendtofile(workingfolder.toStdString() + "/" + copiedsystem.OutputFileName(),true);
            else
                copiedsystem.GetOutputs().write(workingfolder.toStdString() + "/" + copiedsystem.OutputFileName());
    }
    if (copiedsystem.ObservedOutputFileName() != "")
    {
        rtw->AppendLog(std::string("Writing observations ... "));
        if (QString::fromStdString(copiedsystem.ObservedOutputFileName()).contains("/") || QString::fromStdString(copiedsystem.ObservedOutputFileName()).contains("\\"))
            if (copiedsystem.WriteIntermittently())
                copiedsystem.GetObservedOutputs().appendtofile(copiedsystem.ObservedOutputFileName(),true);
            else
                copiedsystem.GetObservedOutputs().write(copiedsystem.ObservedOutputFileName());

        else
            if (copiedsystem.WriteIntermittently())
                copiedsystem.GetObservedOutputs().appendtofile(workingfolder.toStdString() + "/" + copiedsystem.ObservedOutputFileName(),true);
            else
                copiedsystem.GetObservedOutputs().write(workingfolder.toStdString() + "/" + copiedsystem.ObservedOutputFileName());
    }

    copiedsystem.ObjectiveFunctionSet()->GetTimeSeriesSet().write(workingfolder.toStdString() + "/Objective_Function_TimeSeries.txt");
    if (copiedsystem.WriteIntermittently())
    {
        rtw->AppendLog(std::string("Writing objective functions ... "));
        if (copiedsystem.OutputFileName() != "")
        {   if (QString::fromStdString(copiedsystem.OutputFileName()).contains("/") || QString::fromStdString(copiedsystem.OutputFileName()).contains("\\"))
                copiedsystem.GetOutputs().read(copiedsystem.OutputFileName(),true);
            else
                copiedsystem.GetOutputs().read(workingfolder.toStdString() + "/" + copiedsystem.OutputFileName(),true);
        }

        if (QString::fromStdString(copiedsystem.ObservedOutputFileName()).contains("/") || QString::fromStdString(copiedsystem.ObservedOutputFileName()).contains("\\"))
            copiedsystem.GetObservedOutputs().read(copiedsystem.ObservedOutputFileName(),true);
        else
            copiedsystem.GetObservedOutputs().read(workingfolder.toStdString() + "/" + copiedsystem.ObservedOutputFileName(),true);
    }
    copiedsystem.errorhandler.Write(workingfolder.toStdString() + "/errors.txt");
    if (copiedsystem.GetSolutionLogger())
        copiedsystem.GetSolutionLogger()->Close();
    rtw->AppendLog("Saving model json file in '" + workingfolder + "/state.json'" );
    qDebug()<<"Start time was set to "<<copiedsystem.GetTime();
    copiedsystem.SetVal("tstart",copiedsystem.GetTime());
    copiedsystem.SetProp("tstart",copiedsystem.GetTime());
    copiedsystem.SetSystemSettingsObjectProperties("simulation_start_time",QString::number(copiedsystem.GetTime()).toStdString());
    copiedsystem.SavetoJson(workingfolder.toStdString() + "/state.json", addedtemplatefilenames,false, false);

    system.TransferResultsFrom(&copiedsystem);
    system.SetOutputItems();
    CVector FitMeasures(3*copiedsystem.ObservationsCount());
    copiedsystem.ObjectiveFunctionSet()->Calculate();
    CVector ObjectiveFunctionValues = copiedsystem.ObjectiveFunctionSet()->Objective_Values();
    TimeSeriesSet<double> mapped_modeled_results;
    for (unsigned int i=0; i<copiedsystem.ObservationsCount();  i++)
    {
        copiedsystem.observation(i)->CalcMisfit();
        for (unsigned int j=0; j<3; j++)
            if (copiedsystem.observation(i)->fit_measures.size()==3)
                FitMeasures[i*3+j] = copiedsystem.observation(i)->fit_measures[j];
        if (copiedsystem.observation(i)->GetModeledTimeSeries()!=nullptr)
            if (copiedsystem.observation(i)->Variable("observed_data")->GetTimeSeries()!=nullptr)
                mapped_modeled_results.append(copiedsystem.observation(i)->MappedModeledSeries(),copiedsystem.observation(i)->GetName());
    }
    ObjectiveFunctionValues.writetofile(workingfolder.toStdString() + "/" + "objective_function_values.txt");

    // Write fit measures with observation names and labels
    std::ofstream fitfile(workingfolder.toStdString() + "/" + "fit_measures.txt");
    fitfile << "Observation\tMSE\tR2\tNSE\n";
    for (unsigned int i=0; i<copiedsystem.ObservationsCount(); i++)
    {
        fitfile << copiedsystem.observation(i)->GetName();
        if (copiedsystem.observation(i)->fit_measures.size()==3)
            for (unsigned int j=0; j<3; j++)
                fitfile << "\t" << copiedsystem.observation(i)->fit_measures[j];
        else
            fitfile << "\t\t\t";
        fitfile << "\n";
    }
    fitfile.close();

    mapped_modeled_results.write(workingfolder.toStdString() + "/" + "mapped_modeled_results.txt");
    actionrun->setEnabled(true);
    rtw->AppendLog(std::string("All tasks finished!"));
    ui->actionVisualize->setEnabled(true);
    actionviz->setEnabled(true);
    rtw->SetStatus("Finished!");
}

void MainWindow::closeEvent (QCloseEvent *event)
{
    // onexporttocpp() pumps the event loop while an external compiler or solver
    // runs. Letting the close through there would destroy this window while that
    // function is still executing on the stack.
    if (cppExportInProgress) {
        QMessageBox::information(this, tr("Export to C++"),
            tr("A C++ export is still building or running. Cancel it from the progress "
               "window before closing OpenHydroQual."));
        event->ignore();
        return;
    }

    if (!MaybeSaveChanges()) {
        event->ignore();
        return;
    }

    system.stop_triggered = true;
    SaveObjectBrowserSplitterState();
    if (rtw) rtw->close();
    if (logDock) logDock->close();
    event->accept();
}

void MainWindow::onoptimize()
{
    ErrorHandler errs = system.VerifyAllQuantities();
    if (system.ParametersCount()==0)
    {
        LogAllSystemErrors(&errs);
        QMessageBox::question(this, "Errors!", "No parameters have been defined!", QMessageBox::Ok);
        return;
    }
    if (errs.Count()!=0)
    {
        LogAllSystemErrors(&errs);
        QMessageBox::question(this, "Errors!", "There are errors in the values assigned to some of the variables. Check the log window for more details.", QMessageBox::Ok);
        return;
    }
    system.SetSystemSettings();
#ifdef GIFMOD_APP
    {   // GIFMod: one objective over every experiment
        std::string shown;
        delete gifmodModel;
        gifmodModel = new gifmodui::ExperimentModel(system, gifmodui::CurrentExperiments(&system, &shown), shown);
        gifmodModel->SetAllParents();
        gifmodOptimizer = new CGA<gifmodui::ExperimentModel>(gifmodModel);
        gifmodOptimizer->SetParameters(system.object("Optimizer"));
        gifmodOptimizer->filenames.pathname = workingfolder.toStdString() + "/";
        CreateProgressWindow();
        rtw->SetSecondaryProgressVisible(true);
        rtw->SetPrimaryChartXAxisTitle("Generation");
        rtw->SetPrimaryChartYAxisTitle("Objective Function Value");
        rtw->SetPrimaryChartTitle("OFV vs Generation");
        rtw->SetStatus("Optimization");
        rtw->SetPrimaryChartXRange(0, gifmodOptimizer->GA_params.nGen);
        rtw->show();
        rtw->AppendLog(std::string("Optimization Started (") + std::to_string(gifmodui::Experiments::instance().Names().size() > 0 ? gifmodui::Experiments::instance().Names().size() : 1) + " experiment(s)) ...");
        gifmodModel->SetProgressWindow(nullptr);
        gifmodOptimizer->SetProgressWindow(rtw);
        gifmodModel->SetParameterEstimationMode(parameter_estimation_options::optimize);
        if (gifmodOptimizer->optimize() < 0)
        {
            rtw->AppendLog(gifmodOptimizer->last_error);
            rtw->SetStatus("Optimization aborted.");
            QMessageBox::critical(this, "Cannot continue the previous optimization",
                                  QString::fromStdString(gifmodOptimizer->last_error));
            return;
        }
        gifmodOptimizer->Model_out.GetOutputs().write(workingfolder.toStdString() + "/outputs.txt");
        gifmodOptimizer->Model_out.GetObservedOutputs().write(workingfolder.toStdString() + "/observedoutputs.txt");
        for (const auto &[e, m] : gifmodOptimizer->Model_out.ExperimentMisfits())
            rtw->AppendLog("Misfit, " + e + ": " + std::to_string(m));
        system.TransferResultsFrom(&gifmodOptimizer->Model_out);
        system.Parameters() = gifmodOptimizer->Model_out.Parameters();
        system.SetOutputItems();
        rtw->AppendLog(std::string("Optimization Finished! The best parameter values are kept; save to write them to the model."));
        rtw->SetStatus("Finished!");
        return;
    }
#endif
    optimizer = new CGA<System>(&system);
    optimizer->SetParameters(system.object("Optimizer"));
    optimizer->filenames.pathname = workingfolder.toStdString() + "/";
    system.SetAllParents();
    CreateProgressWindow();
    rtw->SetSecondaryProgressVisible(true);
    rtw->SetPrimaryChartXAxisTitle("Generation");
    rtw->SetPrimaryChartYAxisTitle("Objective Function Value");
    rtw->SetPrimaryChartTitle("OFV vs Generation");
    rtw->SetStatus("Optimization");
    rtw->SetPrimaryChartXRange(0, optimizer->GA_params.nGen);
    rtw->SetSecondaryProgressVisible(true);
    rtw->show();
    rtw->AppendLog(std::string("Optimization Started ..."));
    rtw->SetPrimaryChartXRange(0,optimizer->GA_params.nGen);
    system.SetProgressWindow(nullptr);
    optimizer->SetProgressWindow(rtw);
    system.SetParameterEstimationMode(parameter_estimation_options::optimize);
    if (optimizer->optimize() < 0)
    {
        // optimize() refuses to start when "continue_based_on_filename" points
        // at a file that cannot be read, or whose parameters do not match the
        // model exactly. Nothing has been run and no results exist, so report
        // it and stop rather than falling through to the result handling below.
        system.SetParameterEstimationMode();
        rtw->AppendLog(optimizer->last_error);
        rtw->SetStatus("Optimization aborted.");
        QMessageBox::critical(this, "Cannot continue the previous optimization",
                              QString::fromStdString(optimizer->last_error));
        return;
    }
    optimizer->Model_out.GetOutputs().write(workingfolder.toStdString() + "/outputs.txt");
    optimizer->Model_out.GetObservedOutputs().write(workingfolder.toStdString() + "/observedoutputs.txt");
    optimizer->Model_out.errorhandler.Write(workingfolder.toStdString() + "/errors.txt");

    system.TransferResultsFrom(&optimizer->Model_out);
    system.Parameters() = optimizer->Model_out.Parameters();
    system.SetOutputItems();
    system.SetParameterEstimationMode();
    rtw->AppendLog(std::string("Optimization Finished!"));
    rtw->SetStatus("Finished!");
}

void MainWindow::oninverserun()
{
    ErrorHandler errs = system.VerifyAllQuantities();
    if (system.ParametersCount()==0)
    {
        LogAllSystemErrors(&errs);
        QMessageBox::question(this, "Errors!", "No parameters have been defined!", QMessageBox::Ok);
        return;
    }
    if (errs.Count()!=0)
    {
        LogAllSystemErrors(&errs);
        QMessageBox::question(this, "Errors!", "There are errors in the values assigned to some of the variables. Check the log window for more details.", QMessageBox::Ok);
        return;
    }
    system.SetSystemSettings();
    optimizer = new CGA<System>(&system);
    optimizer->SetParameters(system.object("Optimizer"));
    optimizer->filenames.pathname = workingfolder.toStdString() + "/";
    system.SetAllParents();
    CreateProgressWindow();
	rtw->SetPrimaryChartXAxisTitle("Generation");
    rtw->SetPrimaryChartYAxisTitle("-Log Likelihood");
    rtw->SetPrimaryChartTitle("-LL vs Generation");
	rtw->SetStatus("Parameter Estimation");
    rtw->SetPrimaryChartXRange(0, optimizer->GA_params.nGen);
	rtw->SetSecondaryProgressVisible(true);
    rtw->show();
    rtw->AppendLog(std::string("Parameter Estimation Started ..."));
    rtw->SetPrimaryChartXRange(0,optimizer->GA_params.nGen);
    system.SetProgressWindow(nullptr);
    system.SetParameterEstimationMode(parameter_estimation_options::inverse_model);
    optimizer->SetProgressWindow(rtw);
    optimizer->optimize();
    system.TransferResultsFrom(&optimizer->Model_out);
    system.Parameters() = optimizer->Model_out.Parameters();
    system.SetParameterEstimationMode();
    system.SetOutputItems();
    rtw->AppendLog(std::string("Parameter Estimation Finished!"));
    rtw->SetStatus("Finished!");
}

// ---------------------------------------------------------------------------
// Levenberg-Marquardt calibration.
//
// Minimises the same negative log-likelihood the GA minimises, but by
// Gauss-Newton steps on the residual vector, so it needs roughly one model run
// per parameter per iteration instead of a whole population per generation, and
// it can report the parameter covariance the GA cannot.
//
// It is LOCAL: it starts from each parameter's current value. onoptimize()
// writes the GA's estimates back into system.Parameters(), so running this
// straight after an Inverse Run refines that result with no coupling between
// the two classes. From a cold start on a multimodal problem it will find whichever
// optimum is nearest, which is why the GA remains the right first pass.
// ---------------------------------------------------------------------------
void MainWindow::onlevenbergmarquardt()
{
    ErrorHandler errs = system.VerifyAllQuantities();
    if (system.ParametersCount()==0)
    {
        LogAllSystemErrors(&errs);
        QMessageBox::question(this, "Errors!", "No parameters have been defined!", QMessageBox::Ok);
        return;
    }
    if (system.ObservationsCount()==0)
    {
        LogAllSystemErrors(&errs);
        QMessageBox::question(this, "Errors!",
            "Levenberg-Marquardt calibrates against observations, and this model defines none. "
            "Add observations with observed data. Optimize is the action that scores a design "
            "objective-function set instead.", QMessageBox::Ok);
        return;
    }
    if (errs.Count()!=0)
    {
        LogAllSystemErrors(&errs);
        QMessageBox::question(this, "Errors!", "There are errors in the values assigned to some of the variables. Check the log window for more details.", QMessageBox::Ok);
        return;
    }

    system.SetSystemSettings();
    if (lmoptimizer != nullptr) delete lmoptimizer;
    lmoptimizer = new CLM<System>(&system);
    // The settings object is optional: a model saved before LM existed has no
    // "LM" object, and the compiled-in defaults are usable as they stand.
    if (system.object("LM") != nullptr)
        lmoptimizer->SetParameters(system.object("LM"));
    lmoptimizer->filenames.pathname = workingfolder.toStdString() + "/";
    system.SetAllParents();

    CreateProgressWindow();
    rtw->SetSecondaryProgressVisible(true);
    rtw->SetPrimaryChartXAxisTitle("Iteration");
    rtw->SetPrimaryChartYAxisTitle("-Log Likelihood");
    rtw->SetPrimaryChartTitle("-LL vs Iteration");
    rtw->SetStatus("Levenberg-Marquardt");
    rtw->SetPrimaryChartXRange(0, lmoptimizer->LM_params.max_iterations);
    rtw->show();
    rtw->AppendLog(std::string("Levenberg-Marquardt calibration started ..."));
    system.SetProgressWindow(nullptr);
    lmoptimizer->SetProgressWindow(rtw);
    system.SetParameterEstimationMode(parameter_estimation_options::inverse_model);

    const int iterations = lmoptimizer->optimize();

    if (iterations < 0)
    {
        // optimize() refuses before running when the model has no usable
        // residuals, fails to solve at the starting point, or uses a comparison
        // method with no sum-of-squares form. Nothing has been run, so report it
        // and stop; harvesting results that do not exist would be worse.
        system.SetParameterEstimationMode();
        rtw->AppendLog(lmoptimizer->last_error);
        rtw->SetStatus("Calibration aborted.");
        QMessageBox::critical(this, "Cannot run Levenberg-Marquardt",
                              QString::fromStdString(lmoptimizer->last_error));
        return;
    }

    lmoptimizer->Model_out.GetOutputs().write(workingfolder.toStdString() + "/outputs.txt");
    lmoptimizer->Model_out.GetObservedOutputs().write(workingfolder.toStdString() + "/observedoutputs.txt");
    lmoptimizer->Model_out.errorhandler.Write(workingfolder.toStdString() + "/errors.txt");

    system.TransferResultsFrom(&lmoptimizer->Model_out);
    system.Parameters() = lmoptimizer->Model_out.Parameters();
    system.SetOutputItems();
    system.SetParameterEstimationMode();

    rtw->AppendLog("Finished after " + std::to_string(iterations) + " iteration(s) and " +
                   std::to_string(lmoptimizer->model_solves) + " model runs.");
    if (lmoptimizer->covariance_valid)
        rtw->AppendLog("Parameter standard errors and correlations were written to " +
                       lmoptimizer->filenames.covariancefilename + ".");
    else
        rtw->AppendLog(std::string("No parameter covariance was produced: the curvature at the "
                       "solution is singular, so at least one parameter, or one combination of "
                       "them, the data cannot resolve."));
    rtw->SetStatus("Finished!");
}

void MainWindow::onmcmc()
{
    ErrorHandler errs = system.VerifyAllQuantities();
    if (system.ParametersCount()==0)
    {
        LogAllSystemErrors(&errs);
        QMessageBox::question(this, "Errors!", "No parameters have been defined!", QMessageBox::Ok);
        return;
    }
    if (errs.Count()!=0)
    {
        LogAllSystemErrors(&errs);
        QMessageBox::question(this, "Errors!", "There are errors in the values assigned to some of the variables. Check the log window for more details.", QMessageBox::Ok);
        return;
    }
    system.SetSystemSettings();
#ifdef GIFMOD_APP
    {   // GIFMod: the likelihood of every experiment
        std::string shown;
        delete gifmodModel;
        gifmodModel = new gifmodui::ExperimentModel(system, gifmodui::CurrentExperiments(&system, &shown), shown);
        gifmodModel->SetAllParents();
        gifmodMcmc = new CMCMC<gifmodui::ExperimentModel>(gifmodModel);
        gifmodMcmc->FileInformation.outputpath = workingfolder.toStdString() + "/";
        gifmodMcmc->SetParameters(system.object("MCMC"));
        CreateProgressWindow();
        rtw->SetSecondaryChartVisible(true);
        rtw->show();
        rtw->SetStatus("Bayesian Parameter Estimation");
        rtw->AppendLog(std::string("Parameter Estimation Started ..."));
        rtw->SetPrimaryChartXRange(0, gifmodMcmc->MCMC_Settings.total_number_of_samples);
        rtw->SetPrimaryChartXAxisTitle("Sample Number");
        rtw->SetPrimaryChartYAxisTitle("Acceptance Rate");
        rtw->SetPrimaryChartTitle("Acceptance Rate vs Sample Number");
        rtw->SetPrimaryChartYRange(0, 1);
        rtw->SetSecondaryChartXRange(0, gifmodMcmc->MCMC_Settings.total_number_of_samples);
        rtw->SetSecondaryChartXAxisTitle("Sample Number");
        rtw->SetSecondaryChartYAxisTitle("Perturbation coefficient");
        rtw->SetSecondaryChartTitle("Perturbation Coefficient vs Sample Number");
        gifmodModel->SetProgressWindow(nullptr);
        gifmodModel->SetParameterEstimationMode(parameter_estimation_options::inverse_model);
        gifmodMcmc->SetProgressWindow(rtw);
        gifmodMcmc->Perform();
        rtw->AppendLog(std::string("Parameter Estimation Finished!"));
        rtw->SetStatus("Finished");
        return;
    }
#endif
    mcmc = new CMCMC<System>(&system);
    mcmc->FileInformation.outputpath = workingfolder.toStdString() + "/";
    mcmc->SetParameters(system.object("MCMC"));
    system.SetAllParents();
    CreateProgressWindow();
    rtw->SetSecondaryChartVisible(true);
    rtw->show();
	rtw->SetStatus("Bayesian Parameter Estimation");
    rtw->AppendLog(std::string("Parameter Estimation Started ..."));
    rtw->SetPrimaryChartXRange(0,mcmc->MCMC_Settings.total_number_of_samples);
	rtw->SetPrimaryChartXAxisTitle("Sample Number");
	rtw->SetPrimaryChartYAxisTitle("Acceptance Rate");
	rtw->SetPrimaryChartTitle("Acceptance Rate vs Sample Number");
    rtw->SetPrimaryChartKeepMinYAtZero(true);  // Keep minimum Y at zero
    rtw->SetPrimaryChartAutoScale(true);        // Enable auto-scaling for max
    rtw->SetPrimaryChartYRange(0, 1);
    rtw->SetSecondaryChartXRange(0,mcmc->MCMC_Settings.total_number_of_samples);
    rtw->SetSecondaryChartYRange(0, 1);
    rtw->SetSecondaryChartAutoScale(true);
	rtw->SetSecondaryChartXAxisTitle("Sample Number");
	rtw->SetSecondaryChartYAxisTitle("Perturbation coefficient");
	rtw->SetSecondaryChartTitle("Perturbation Coefficient vs Sample Number");
    rtw->SetSecondaryChartKeepMinYAtZero(true);  // Keep minimum Y at zero
    rtw->SetSecondaryChartAutoScale(true);        // Enable auto-scaling for max
    system.SetProgressWindow(nullptr);
    system.SetParameterEstimationMode(parameter_estimation_options::inverse_model);
    mcmc->SetProgressWindow(rtw);
    mcmc->Perform();

    rtw->AppendLog(std::string("Parameter Estimation Finished!"));
    rtw->SetStatus("Finished");
}

#ifndef QCharts
Plotter* MainWindow::Plot(TimeSeries<timeseriesprecision>& plotitem, bool allowtime)
{
    Plotter* plotter = new Plotter(this);
    plotter->PlotData(plotitem,allowtime);
    plotter->show();
    return plotter;
}

Plotter* MainWindow::Plot(TimeSeriesSet<timeseriesprecision>& plotitem, bool allowtime)
{
    Plotter* plotter = new Plotter(this);
    qDebug()<<"plotting ...";
    plotter->PlotData(plotitem, allowtime);
    qDebug()<<"Showing plot";
    plotter->show();
    return plotter;
}

Plotter* MainWindow::Plot(TimeSeries<timeseriesprecision>& plotmodeled, TimeSeries<timeseriesprecision>& plotobserved)
{
    Plotter* plotter = new Plotter(this);
    if (plotmodeled.n>0)
        plotter->PlotData(plotmodeled,false, "line");
    if (plotobserved.n>0)
    plotter->AddData(plotobserved,false, "dots");
    plotter->show();
    return plotter;
}
#else
QPlotWindow* MainWindow::Plot(TimeSeries<timeseriesprecision>& plotitem, bool allowtime)
{
    QPlotWindow* plotter = new QPlotWindow(this);
    plotter->PlotData(plotitem,allowtime);
    plotter->show();
    return plotter;
}

QPlotWindow* MainWindow::Plot(TimeSeries<timeseriesprecision>& plotitem, Quan* quan, bool allowtime)
{
    QPlotWindow* plotter = new QPlotWindow(this);
    plotter->SetQuantity(quan);  // Set the Quan before plotting
    plotter->PlotData(plotitem, allowtime);
    plotter->show();
    return plotter;
}

QPlotWindow* MainWindow::Plot(TimeSeriesSet<timeseriesprecision>& plotitem, bool allowtime)
{
    QPlotWindow* plotter = new QPlotWindow(this);
    qDebug()<<"plotting ...";
    plotter->PlotData(plotitem, allowtime);
    qDebug()<<"Showing plot";
    plotter->show();
    return plotter;
}

QPlotWindow* MainWindow::Plot(TimeSeries<timeseriesprecision>& plotmodeled, TimeSeries<timeseriesprecision>& plotobserved)
{
    QPlotWindow* plotter = new QPlotWindow(this);
    if (plotmodeled.size()>0)
        plotter->PlotData(plotmodeled,false, "line");
    if (plotobserved.size()>0)
    plotter->AddData(plotobserved,false, "dots");
    plotter->show();
    return plotter;
}
#endif


void MainWindow::onAddItemThroughTreeViewRightClick()
{
    QObject* obj = sender();
    if (obj->property("group")=="Parameters")
        onaddparameter();
    if (obj->property("group")=="Objective Functions")
        onaddobjectivefunction();
    if (obj->property("group")=="Reactions")
        onaddreaction();
    if (obj->property("group")=="Reaction Parameters")
        onaddreactionparameter();
    if (obj->property("group")=="Constituents")
        onaddconstituent();
    if (obj->property("group")=="Observations")
        onaddobservation();


    //counts[obj->objectName()] = counts[obj->objectName()] + 1;
        //qDebug() << "entity added! " << obj->objectName();
        //Entity* item = new Entity(obj->objectName(), obj->objectName() + QString::number(counts[obj->objectName()]), diagramview, QString::fromStdString(system.GetMetaModel()->GetItem(obj->objectName().toStdString())->CategoryType()));


}

void MainWindow::loadnewtemplate()
{
    QString fileName = QFileDialog::getOpenFileName(this,
            tr("Open"), QString::fromStdString(RESOURCE_DIRECTORY),
            tr("Script files (*.json);; All files (*.*)"),nullptr,QFileDialog::DontUseNativeDialog);


    if (fileName!="")
    {
        system.clear();
        system.GetMetaModel()->Clear();
        system.GetQuanTemplate(fileName.toStdString());
        system.ReadSystemSettingsTemplate(entitiesfilename);
        ui->mainToolBar->clear();
        BuildObjectsToolBar();
        ReCreateObjectsMenu();
        RefreshTreeView();
        maintemplatefilename = fileName.toStdString();
    }

}

void MainWindow::addplugin()
{
    QString fileName = QFileDialog::getOpenFileName(this,
            tr("Open"), "",
            tr("Script files (*.json);; All files (*.*)"),nullptr,QFileDialog::DontUseNativeDialog);


    if (fileName!="")
    {
        if (system.AppendQuanTemplate(fileName.toStdString()))
        {   ui->mainToolBar->clear();
            BuildObjectsToolBar();
            ReCreateObjectsMenu();
            RefreshTreeView();
            addedtemplatefilenames.push_back(fileName.toStdString());
            SetModified();
        }
        else
        {
            LogError("Error in file '" + filename + "' :" +  QString::fromStdString(system.GetMetaModel()->GetLastError()));
        }
    }

}

void MainWindow::addplugin(const QString &fileName)
{

    if (fileName!="")
    {
        if (system.AppendQuanTemplate(fileName.toStdString()))
        {   ui->mainToolBar->clear();
            system.AddConstituentRelatePropertiestoMetalModel();
            BuildObjectsToolBar();
            ReCreateObjectsMenu();
            RefreshTreeView();
            addedtemplatefilenames.push_back(fileName.toStdString());
            SetModified();
        }
        else
        {
            LogError("Error in file '" + filename + "' :" +  QString::fromStdString(system.GetMetaModel()->GetLastError()));
        }
    }

}

void MainWindow::adddefaultpluging()
{
    Wizard_select_dialog *Wizard_Select_Form = new Wizard_select_dialog(this);
    Wizard_Select_Form->show();
}

void MainWindow::optionsdialog()
{
    OptionsDialog *Options_Dialog = new OptionsDialog(this);
    Options_Dialog->show();

}

void MainWindow::loadresults()
{
    // Start in the model's folder (where the run wrote its output), not the default Documents folder.
    QString fileName = QFileDialog::getOpenFileName(this,
            tr("Open"), workingfolder,
            tr("Output files (*.txt);; All files (*.*)"),nullptr,QFileDialog::DontUseNativeDialog);

    // Cancelled: an empty name used to be read as an output file, which emptied the model's outputs
    // or threw an unhandled exception and crashed the program.
    if (fileName.isEmpty())
        return;

    QApplication::setOverrideCursor(Qt::WaitCursor);

    try {
        TimeSeriesSet<double> outputs(fileName.toStdString(), true);
        TimeSeriesSet<double> past_output = system.GetOutputs();
        system.GetOutputs() = outputs;

        if (!system.SetLoadedOutputItems())
        {
            system.GetOutputs() = past_output;
            QApplication::restoreOverrideCursor();  // Restore before dialog
            QMessageBox::critical(this, "Output file not correct!",
                                  "The file does not contains the results of the model",
                                  QMessageBox::Ok);
        }
        else
        {
            QApplication::restoreOverrideCursor();  // Restore before dialog
            QMessageBox::information(this, "Output file loaded!",
                                     "Output file loaded successfully!",
                                     QMessageBox::Ok);
            ui->actionVisualize->setEnabled(true);
            actionviz->setEnabled(true);
        }
    }
    catch (...) {
        // An unreadable file must not take the whole program down.
        QApplication::restoreOverrideCursor();
        QMessageBox::critical(this, "Output file not loaded",
                              "The file could not be read as an OpenHydroQual output file:\n" + fileName,
                              QMessageBox::Ok);
    }

}


bool MainWindow::Log(const QString &s)
{
    LogWindow->AppendText(s);
    return true;
}

bool MainWindow::LogError(const QString &s)
{
    LogWindow->AppendError(s);
    // An error is worth surfacing the log for, even if the user had collapsed it.
    if (logDock)
        logDock->show();
    return true;
}

bool MainWindow::LogAddDelete(const QString &s)
{
    LogWindow->AppendBlue(s);
    return true;
}

void MainWindow::SetFileName(const QString &_filename)
{
    filename = _filename;
    UpdateWindowTitle();
}

void MainWindow::UpdateWindowTitle()
{
    const QString shownname = filename.trimmed().isEmpty() ? QString("unnamed.ohq")
                                                           : QFileInfo(filename).fileName();
#ifdef GIFMOD_APP
    setWindowTitle("GIFMod: " + shownname + (modelModified ? " *" : ""));
    return;
#endif
    setWindowTitle("OpenHydroQual: " + shownname + (modelModified ? " *" : ""));
}

void MainWindow::SetModified(bool modified)
{
    modelModified = modified;
    UpdateWindowTitle();
}

static void RenameTreeItems(QTreeWidgetItem *item, const QString &oldname, const QString &newname)
{
    if (item->data(0, Qt::UserRole) == "child" && item->text(0) == oldname)
        item->setText(0, newname);
    for (int i = 0; i < item->childCount(); i++)
        RenameTreeItems(item->child(i), oldname, newname);
}

void MainWindow::OnObjectRenamed(const QString &oldname, const QString &newname, QuanSet *quanset)
{
    system.RenameObjectReferences(oldname.toStdString(), newname.toStdString());
    for (int i = 0; i < ui->treeWidget->topLevelItemCount(); i++)
        RenameTreeItems(ui->treeWidget->topLevelItem(i), oldname, newname);
    if (quanset != nullptr)
        SetPropertyWindowTitle(newname + ":" + QString::fromStdString(quanset->Description()));
}

bool MainWindow::MaybeSaveChanges()
{
    if (!modelModified)
        return true;

    const QString shownname = filename.trimmed().isEmpty() ? QString("unnamed.ohq")
                                                           : QFileInfo(filename).fileName();
    QMessageBox::StandardButton resBtn = QMessageBox::warning(this, "OpenHydroQual",
                tr("'%1' has unsaved changes.\n\nDo you want to save them?").arg(shownname),
                QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel,
                QMessageBox::Save);

    if (resBtn == QMessageBox::Cancel)
        return false;
    if (resBtn == QMessageBox::Discard)
        return true;

    onsave();
    // A cancelled "Save As" leaves the model modified, so the caller must not proceed.
    return !modelModified;
}

void MainWindow::readRecentFilesList()
{
//	//qDebug() << localAppFolderAddress();
//	QString add = localAppFolderAddress();
    ifstream file(localAppFolderAddress().toStdString()+RECENT);
    int count = 0;
    if (file.good())
    {
        string line;
        while (!file.eof())
        {
            getline(file, line);
            count++;
        }
        file.close();
    }

    file.open(localAppFolderAddress().toStdString() + RECENT);
    int n = 0;
    if (file.good())
    {
        string line;
        while (!file.eof())
        {
            getline(file, line);
            n++;
            QString fileName = QString::fromStdString(line);
            //qDebug() << fileName; QString::fromStdString(line);
            if (n>count-max_num_recent_files)
                addToRecentFiles(fileName, false);

        }
        file.close();

    }
}
void MainWindow::addToRecentFiles(QString fileName, bool addToFile)
{
    bool rewriteFile = false;
    if (recentFiles.contains(fileName) && fileName.trimmed() != "")
        if (recentFiles.indexOf(fileName) != recentFiles.count()-1)
        {
            ui->menuRecent->removeAction(ui->menuRecent->actions()[recentFiles.size() - 1 - recentFiles.indexOf(fileName)]);
            recentFiles.removeOne(fileName);
            addToFile = false;
            rewriteFile = true;
        }

    if (!recentFiles.contains(fileName) && fileName.trimmed() != "")
    {
        recentFiles.append(fileName);
        //		QAction * a = ui->menuRecent->addAction(fileName);// , this, SLOT(recentItem()));
        QAction * fileNameAction = new QAction(fileName, nullptr);
        if (ui->menuRecent->actions().size())
            ui->menuRecent->insertAction(ui->menuRecent->actions()[0], fileNameAction);
        else
            ui->menuRecent->addAction(fileNameAction);
        QObject::connect(fileNameAction, SIGNAL(triggered()), this, SLOT(on_actionRecent_triggered()));

        if (addToFile)
        {
            CreateFileIfDoesNotExist(localAppFolderAddress() + RECENT);
            ofstream file(localAppFolderAddress().toStdString() + RECENT, fstream::app);
            if (file.good())
                file << fileName.toStdString() << std::endl;
            file.close();
        }
        if (rewriteFile)
            writeRecentFilesList();
    }
}

void MainWindow::writeRecentFilesList()
{
    ofstream file(localAppFolderAddress().toStdString() + RECENT);
    if (file.good())
    {
        foreach (QString fileName , recentFiles)
            file << fileName.toStdString() << std::endl;
    }
    file.close();
}

QString localAppFolderAddress() {
    #ifdef _WIN32
    TCHAR szPath[MAX_PATH];

    if (SUCCEEDED(SHGetFolderPath(NULL,
        CSIDL_LOCAL_APPDATA | CSIDL_FLAG_CREATE,
        NULL,
        0,
        szPath)))
    {
        return QString("%1/").arg(QString::fromStdWString(szPath));
        //PathAppend(szPath, TEXT("New Doc.txt"));
        //HANDLE hFile = CreateFile(szPath, ...);
    }
#else
    return QString();
#endif
}

void MainWindow::on_actionRecent_triggered()
{
    QAction* a = static_cast<QAction*> (QObject::sender());
    QString fileName = a->text();
    // A failed or cancelled load must leave the current model and its undo history alone.
    if (!LoadModel(fileName))
        return;

    addToRecentFiles(fileName, false);
    undoData = UndoData(this);
    undoData.AppendtoLast(&system);
    if (undoData.active==0) InactivateUndo();
    if (undoData.active==undoData.Systems.size()-1) InactivateRedo();
    SetModified(false);
}

void MainWindow::removeFromRecentList(QAction* selectedFileAction)
{
    recentFiles.removeAll(selectedFileAction->text());
    ui->menuRecent->removeAction(selectedFileAction);
    writeRecentFilesList();
}

void MainWindow::saveSceneToSvg(const QString &filename) {

    QSize sceneSize = GetDiagramView()->MainGraphicsScene->sceneRect().size().toSize();

    QSvgGenerator generator;
    generator.setFileName(filename);
    generator.setSize(sceneSize);
    generator.setViewBox(QRect(0, 0, sceneSize.width(), sceneSize.height()));
    generator.setDescription(QObject::tr("My canvas exported to Svg"));
    generator.setTitle(filename);
    QPainter painter;
    painter.begin(&generator);
    GetDiagramView()->MainGraphicsScene->render(&painter);
    painter.end();


}

bool MainWindow::CreateFileIfDoesNotExist(QString fileName)
{
    QFileInfo check_file(fileName);
    bool success = false; 
    if (!check_file.exists())
    {
        QFile filetobecreated(fileName);
        success = filetobecreated.open(QIODevice::WriteOnly);
        filetobecreated.close();
    }
    return success; 
}

void MainWindow::AddStatetoUndoData()
{
    undoData.AppendtoLast(&system);
    SetModified();
}


void MainWindow::SetActiveUndo()
{
    undoData.SetActiveSystem(&system);
}

void MainWindow::onCreate2dArray()
{
    GridGenerator gridgenerator(this);
    gridgenerator.exec();
    // Automatically deleted when going out of scope
}

void MainWindow::onConnectArrays()
{
    ArrayConnector connector(this);
    connector.exec();
}

// Add this to your MainWindow class header (.h file):
// 
// In the public slots section:
//     void onimport();
// 
// In the private section:
//     struct NameConflict {
//         QString objectType;
//         QString objectName;
//         QString suggestedNewName;
//     };
//     QList<NameConflict> checkForNameConflicts(System* importSystem);
//     bool resolveNameConflicts(Script& importScript, const QList<NameConflict>& conflicts);

// ========================================================================
// Implementation code for MainWindow.cpp:
// ========================================================================

void MainWindow::onimport()
{
    QString fileName = QFileDialog::getOpenFileName(this,
        tr("Import Model"), workingfolder,
        tr("OpenHydroQual files (*.ohq);; All files (*.*)"),
        nullptr, QFileDialog::DontUseNativeDialog);

    if (fileName.isEmpty())
        return;

    // Create a temporary system to load the import file
    System importSystem;
    Script importScript(fileName.toStdString(), &importSystem);
    importSystem.SetWorkingFolder(QFileInfo(fileName).canonicalPath().toStdString() + "/");

    // Execute the script to populate the import system
    bool scriptSuccess = importSystem.CreateFromScript(importScript, "");
    if (!scriptSuccess)
    {
        // Check if at least one object was created
        bool hasObjects = (importSystem.BlockCount() > 0 ||
            importSystem.LinksCount() > 0 ||
            importSystem.SourcesCount() > 0 ||
            importSystem.ObservationsCount() > 0 ||
            importSystem.ConstituentsCount() > 0 ||
            importSystem.ReactionsCount() > 0 ||
            importSystem.ReactionParametersCount() > 0 ||
            importSystem.ParametersCount() > 0 ||
            importSystem.ObjectiveFunctions().size() > 0);

        if (!hasObjects)
        {
            QMessageBox::critical(this, tr("Import Error"),
                tr("Failed to load the import file. No objects were created."));
            LogAllSystemErrors();
            return;
        }
        else
        {
            QMessageBox::warning(this, tr("Import Warning"),
                tr("The import file had errors, but some objects were created successfully. "
                    "Import will continue with the objects that loaded correctly."));
        }
    }

    QList<NameConflict> conflicts = checkForNameConflicts(&importSystem);

    if (!conflicts.isEmpty())
    {
        // Show conflict resolution dialog
        if (!resolveNameConflicts(importScript, conflicts))
        {
            // User cancelled the import
            return;
        }

        // Recreate the import system with renamed objects
        importSystem.clear();
        importSystem.addedtemplates.clear();

        // Re-execute the modified script
        bool scriptSuccess = importSystem.CreateFromScript(importScript, "");

        // Check if at least one object was created
        bool hasObjects = (importSystem.BlockCount() > 0 ||
            importSystem.LinksCount() > 0 ||
            importSystem.SourcesCount() > 0 ||
            importSystem.ObservationsCount() > 0 ||
            importSystem.ConstituentsCount() > 0 ||
            importSystem.ReactionsCount() > 0 ||
            importSystem.ReactionParametersCount() > 0 ||
            importSystem.ParametersCount() > 0 ||
            importSystem.ObjectiveFunctions().size() > 0);

        if (!hasObjects)
        {
            QMessageBox::critical(this, tr("Import Error"),
                tr("Failed to apply name changes. Import cancelled."));
            return;
        }
        else if (!scriptSuccess)
        {
            QMessageBox::warning(this, tr("Import Warning"),
                tr("Some errors occurred while applying changes, but objects were created. Import will continue."));
        }
    }

    bool hasPositionConflict = false;
    double maxShift = 0.0;

    for (unsigned int i = 0; i < importSystem.BlockCount(); i++)
    {
        Block* importBlock = importSystem.block(i);
        if (!importBlock || !importBlock->HasQuantity("x") || !importBlock->HasQuantity("y"))
            continue;

        double importX = importBlock->GetVal("x");
        double importY = importBlock->GetVal("y");
        double importWidth = importBlock->HasQuantity("_width") ? importBlock->GetVal("_width") : 0.0;
        double importHeight = importBlock->HasQuantity("_height") ? importBlock->GetVal("_height") : 0.0;
        double importThreshold = sqrt(importWidth * importWidth + importHeight * importHeight);

        // Check against all blocks in the host system
        for (unsigned int j = 0; j < system.BlockCount(); j++)
        {
            Block* hostBlock = system.block(j);
            if (!hostBlock || !hostBlock->HasQuantity("x") || !hostBlock->HasQuantity("y"))
                continue;

            double hostX = hostBlock->GetVal("x");
            double hostY = hostBlock->GetVal("y");
            double hostWidth = hostBlock->HasQuantity("_width") ? hostBlock->GetVal("_width") : 0.0;
            double hostHeight = hostBlock->HasQuantity("_height") ? hostBlock->GetVal("_height") : 0.0;
            double hostThreshold = sqrt(hostWidth * hostWidth + hostHeight * hostHeight);

            // Calculate distance between blocks
            double dx = importX - hostX;
            double dy = importY - hostY;
            double distance = sqrt(dx * dx + dy * dy);

            // Use the maximum threshold of the two blocks
            double threshold = std::max(importThreshold, hostThreshold);

            // If blocks are too close, we have a conflict
            if (distance < threshold)
            {
                hasPositionConflict = true;
                // Calculate how far right we need to shift to clear this block
                double requiredShift = hostX + hostWidth + importWidth - importX + 50.0; // Add 50 unit padding
                maxShift = std::max(maxShift, requiredShift);
            }
        }
    }

    // If there's a position conflict, translate the import system
    if (hasPositionConflict)
    {
        importSystem.Translate(maxShift, 0.0);
        qDebug() << "Translated import model by" << maxShift << "units to avoid position conflicts";
    }

    // Add templates from import file if they don't exist
    for (const string& templateName : importSystem.addedtemplates)
    {
        if (aquiutils::lookup(system.addedtemplates, templateName) == -1)
        {
            // Try to add the template
            if (!system.AppendQuanTemplate(templateName))
            {
                // Try with just the filename in the default template path
                if (!system.AppendQuanTemplate(system.DefaultTemplatePath() +
                    aquiutils::GetOnlyFileName(templateName)))
                {
                    QMessageBox::warning(this, tr("Template Warning"),
                        tr("Template '%1' could not be loaded. Some objects may not function correctly.")
                        .arg(QString::fromStdString(templateName)));
                }
            }
        }
    }

    // Now merge the objects from importSystem into the main system
    // Blocks
    for (unsigned int i = 0; i < importSystem.BlockCount(); i++)
    {
        Block* importBlock = importSystem.block(i);
        Block newBlock = *importBlock;  // Copy the block
        system.AddBlock(newBlock);

        // Copy all properties
        Block* addedBlock = system.block(newBlock.GetName());
        if (addedBlock)
        {
            *addedBlock = *importBlock;
        }
    }

    // Links
    for (unsigned int i = 0; i < importSystem.LinksCount(); i++)
    {
        Link* importLink = importSystem.link(i);

        // Get source and target block names
        Object* sourceBlock = importLink->GetConnectedBlock(Expression::loc::source);
        Object* targetBlock = importLink->GetConnectedBlock(Expression::loc::destination);

        if (!sourceBlock || !targetBlock)
        {
            QMessageBox::warning(this, tr("Import Warning"),
                tr("Link '%1' has invalid connections and will be skipped.")
                .arg(QString::fromStdString(importLink->GetName())));
            continue;
        }

        string fromBlock = sourceBlock->GetName();
        string toBlock = targetBlock->GetName();

        // Create a new link with proper connections in the target system
        Link newLink;
        newLink.SetName(importLink->GetName());
        newLink.SetType(importLink->GetType());

        if (system.AddLink(newLink, fromBlock, toBlock))
        {
            // Now copy the quantities/properties without copying pointers
            Link* addedLink = system.link(newLink.GetName());
            if (addedLink)
            {
                addedLink->CopyQuantitiesFrom(importLink);
            }
        }
        else
        {
            QMessageBox::warning(this, tr("Import Warning"),
                tr("Link '%1' could not be added. Check that source and target blocks exist.")
                .arg(QString::fromStdString(newLink.GetName())));
        }
    }

    // Sources
    for (unsigned int i = 0; i < importSystem.SourcesCount(); i++)
    {
        Source* importSource = importSystem.source(i);
        Source newSource = *importSource;
        system.AddSource(newSource);

        Source* addedSource = system.source(newSource.GetName());
        if (addedSource)
        {
            *addedSource = *importSource;
        }
    }

    // Observations
    for (unsigned int i = 0; i < importSystem.ObservationsCount(); i++)
    {
        Observation* importObs = importSystem.observation(i);
        Observation newObs = *importObs;
        system.AddObservation(newObs);

        Observation* addedObs = system.observation(newObs.GetName());
        if (addedObs)
        {
            *addedObs = *importObs;
        }
    }

    // Constituents
    for (unsigned int i = 0; i < importSystem.ConstituentsCount(); i++)
    {
        Constituent* importConst = importSystem.constituent(i);
        Constituent newConst = *importConst;
        system.AddConstituent(newConst);

        Constituent* addedConst = system.constituent(newConst.GetName());
        if (addedConst)
        {
            *addedConst = *importConst;
        }
    }

    // Reactions
    for (unsigned int i = 0; i < importSystem.ReactionsCount(); i++)
    {
        Reaction* importRxn = importSystem.reaction(i);
        Reaction newRxn = *importRxn;
        system.AddReaction(newRxn);

        Reaction* addedRxn = system.reaction(newRxn.GetName());
        if (addedRxn)
        {
            *addedRxn = *importRxn;
        }
    }

    // Reaction Parameters
    for (unsigned int i = 0; i < importSystem.ReactionParametersCount(); i++)
    {
        RxnParameter* importRxnParam = importSystem.reactionparameter(i);
        RxnParameter newRxnParam = *importRxnParam;
        system.AddReactionParameter(newRxnParam);

        RxnParameter* addedRxnParam = system.reactionparameter(newRxnParam.GetName());
        if (addedRxnParam)
        {
            *addedRxnParam = *importRxnParam;
        }
    }

    // Parameters
    for (unsigned int i = 0; i < importSystem.ParametersCount(); i++)
    {
        Parameter* importParam = importSystem.GetParameter(i);
        if (importParam && system.parameter(importParam->GetName()) == nullptr)
        {
            system.AppendParameter(importParam->GetName(), *importParam);
        }
    }

    // Objective Functions
    for (unsigned int i = 0; i < importSystem.ObjectiveFunctions().size(); i++)
    {
        Objective_Function* importObjFunc = importSystem.objectivefunction(i);
        if (importObjFunc && system.objectivefunction(importObjFunc->GetName()) == nullptr)
        {
            system.AppendObjectiveFunction(importObjFunc->GetName(), *importObjFunc);
        }
    }

    // Update the system
    system.SetAllParents();
    system.SetVariableParents();

    // Update the added templates list
    addedtemplatefilenames = system.addedtemplates;

    // Refresh the UI
    PopulatePropertyTable(nullptr);
    dView->DeleteAllItems();
    RecreateGraphicItemsFromSystem();
    RefreshTreeView();
    BuildObjectsToolBar();
    ReCreateObjectsMenu();
    LogAllSystemErrors();

    // Update undo system
    AddStatetoUndoData();
    if (undoData.active == 0) InactivateUndo();
    if (undoData.active == undoData.Systems.size() - 1) InactivateRedo();

    QMessageBox::information(this, tr("Import Complete"),
        tr("Model imported successfully."));
}

QList<MainWindow::NameConflict> MainWindow::checkForNameConflicts(System* importSystem)
{
    QList<NameConflict> conflicts;

    // Check blocks
    for (unsigned int i = 0; i < importSystem->BlockCount(); i++)
    {
        Block* importBlock = importSystem->block(i);
        if (system.block(importBlock->GetName()) != nullptr)
        {
            NameConflict conflict;
            conflict.objectType = "Block";
            conflict.objectName = QString::fromStdString(importBlock->GetName());
            conflict.suggestedNewName = conflict.objectName + "_imported";
            conflicts.append(conflict);
        }
    }

    // Check links
    for (unsigned int i = 0; i < importSystem->LinksCount(); i++)
    {
        Link* importLink = importSystem->link(i);
        if (system.link(importLink->GetName()) != nullptr)
        {
            NameConflict conflict;
            conflict.objectType = "Link";
            conflict.objectName = QString::fromStdString(importLink->GetName());
            conflict.suggestedNewName = conflict.objectName + "_imported";
            conflicts.append(conflict);
        }
    }

    // Check sources
    for (unsigned int i = 0; i < importSystem->SourcesCount(); i++)
    {
        Source* importSource = importSystem->source(i);
        if (system.source(importSource->GetName()) != nullptr)
        {
            NameConflict conflict;
            conflict.objectType = "Source";
            conflict.objectName = QString::fromStdString(importSource->GetName());
            conflict.suggestedNewName = conflict.objectName + "_imported";
            conflicts.append(conflict);
        }
    }

    // Check observations
    for (unsigned int i = 0; i < importSystem->ObservationsCount(); i++)
    {
        Observation* importObs = importSystem->observation(i);
        if (system.observation(importObs->GetName()) != nullptr)
        {
            NameConflict conflict;
            conflict.objectType = "Observation";
            conflict.objectName = QString::fromStdString(importObs->GetName());
            conflict.suggestedNewName = conflict.objectName + "_imported";
            conflicts.append(conflict);
        }
    }

    // Check constituents
    for (unsigned int i = 0; i < importSystem->ConstituentsCount(); i++)
    {
        Constituent* importConst = importSystem->constituent(i);
        if (system.constituent(importConst->GetName()) != nullptr)
        {
            NameConflict conflict;
            conflict.objectType = "Constituent";
            conflict.objectName = QString::fromStdString(importConst->GetName());
            conflict.suggestedNewName = conflict.objectName + "_imported";
            conflicts.append(conflict);
        }
    }

    // Check reactions
    for (unsigned int i = 0; i < importSystem->ReactionsCount(); i++)
    {
        Reaction* importRxn = importSystem->reaction(i);
        if (system.reaction(importRxn->GetName()) != nullptr)
        {
            NameConflict conflict;
            conflict.objectType = "Reaction";
            conflict.objectName = QString::fromStdString(importRxn->GetName());
            conflict.suggestedNewName = conflict.objectName + "_imported";
            conflicts.append(conflict);
        }
    }

    // Check reaction parameters
    for (unsigned int i = 0; i < importSystem->ReactionParametersCount(); i++)
    {
        RxnParameter* importRxnParam = importSystem->reactionparameter(i);
        if (system.reactionparameter(importRxnParam->GetName()) != nullptr)
        {
            NameConflict conflict;
            conflict.objectType = "Reaction Parameter";
            conflict.objectName = QString::fromStdString(importRxnParam->GetName());
            conflict.suggestedNewName = conflict.objectName + "_imported";
            conflicts.append(conflict);
        }
    }

    // Check parameters
    for (unsigned int i = 0; i < importSystem->ParametersCount(); i++)
    {
        Parameter* importParam = importSystem->GetParameter(i);
        if (importParam && system.parameter(importParam->GetName()) != nullptr)
        {
            NameConflict conflict;
            conflict.objectType = "Parameter";
            conflict.objectName = QString::fromStdString(importParam->GetName());
            conflict.suggestedNewName = conflict.objectName + "_imported";
            conflicts.append(conflict);
        }
    }

    // Check objective functions
    for (unsigned int i = 0; i < importSystem->ObjectiveFunctions().size(); i++)
    {
        Objective_Function* importObjFunc = importSystem->objectivefunction(i);
        if (importObjFunc && system.objectivefunction(importObjFunc->GetName()) != nullptr)
        {
            NameConflict conflict;
            conflict.objectType = "Objective Function";
            conflict.objectName = QString::fromStdString(importObjFunc->GetName());
            conflict.suggestedNewName = conflict.objectName + "_imported";
            conflicts.append(conflict);
        }
    }

    return conflicts;
}

bool MainWindow::resolveNameConflicts(Script& importScript, const QList<NameConflict>& conflicts)
{
    // Create a dialog to show conflicts and get new names
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Resolve Name Conflicts"));
    dialog.setMinimumWidth(600);

    QVBoxLayout* mainLayout = new QVBoxLayout(&dialog);

    QLabel* headerLabel = new QLabel(tr("The following objects have name conflicts with existing objects.\n"
        "Please provide new names for the imported objects:"));
    mainLayout->addWidget(headerLabel);

    // Create a table to show conflicts
    QTableWidget* table = new QTableWidget(conflicts.size(), 3, &dialog);
    table->setHorizontalHeaderLabels(QStringList() << tr("Type") << tr("Original Name") << tr("New Name"));
    table->horizontalHeader()->setStretchLastSection(true);
    table->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed);

    QMap<QString, QString> nameMapping;  // Original name -> New name

    for (int i = 0; i < conflicts.size(); i++)
    {
        QTableWidgetItem* typeItem = new QTableWidgetItem(conflicts[i].objectType);
        typeItem->setFlags(typeItem->flags() & ~Qt::ItemIsEditable);
        table->setItem(i, 0, typeItem);

        QTableWidgetItem* originalItem = new QTableWidgetItem(conflicts[i].objectName);
        originalItem->setFlags(originalItem->flags() & ~Qt::ItemIsEditable);
        table->setItem(i, 1, originalItem);

        QTableWidgetItem* newNameItem = new QTableWidgetItem(conflicts[i].suggestedNewName);
        table->setItem(i, 2, newNameItem);
    }

    mainLayout->addWidget(table);

    // Add buttons
    QDialogButtonBox* buttonBox = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    mainLayout->addWidget(buttonBox);

    connect(buttonBox, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    if (dialog.exec() != QDialog::Accepted)
    {
        return false;  // User cancelled
    }

    // Collect the new names
    for (int i = 0; i < conflicts.size(); i++)
    {
        QString newName = table->item(i, 2)->text().trimmed();
        if (newName.isEmpty())
        {
            QMessageBox::warning(this, tr("Invalid Name"),
                tr("New name for %1 '%2' cannot be empty.")
                .arg(conflicts[i].objectType)
                .arg(conflicts[i].objectName));
            return false;
        }
        nameMapping[conflicts[i].objectName] = newName;
    }

    // Now modify the script commands to use the new names
    for (int i = 0; i < importScript.CommandsCount(); i++)
    {
        Command* cmd = importScript[i];

        // Get reference to assignments map using the accessor method
        // NOTE: You must add GetAssignments() method to Command.h:
        //       map<string, string>& GetAssignments() { return assignments; }
        map<string, string>& assignments = cmd->GetAssignments();

        // Check if this command creates an object with a conflicting name
        if (aquiutils::tolower(cmd->Keyword()) == "create")
        {
            if (assignments.count("name") > 0)
            {
                QString originalName = QString::fromStdString(assignments["name"]);
                if (nameMapping.contains(originalName))
                {
                    // Update the name in the command
                    assignments["name"] = nameMapping[originalName].toStdString();
                }
            }
        }

        // Also need to update references in other commands (like setvalue, setasparameter, etc.)
        if (assignments.count("object") > 0)
        {
            QString objectName = QString::fromStdString(assignments["object"]);
            if (nameMapping.contains(objectName))
            {
                assignments["object"] = nameMapping[objectName].toStdString();
            }
        }

        // Update link from/to references
        if (assignments.count("from") > 0)
        {
            QString fromName = QString::fromStdString(assignments["from"]);
            if (nameMapping.contains(fromName))
            {
                assignments["from"] = nameMapping[fromName].toStdString();
            }
        }

        if (assignments.count("to") > 0)
        {
            QString toName = QString::fromStdString(assignments["to"]);
            if (nameMapping.contains(toName))
            {
                assignments["to"] = nameMapping[toName].toStdString();
            }
        }
    }

    return true;
}

void MainWindow::onVisualize()
{

    if (GetSystem()->GetOutputs().size()>0)
    {
        // Create and show the visualization dialog
        VisualizationDialog* vizDialog = new VisualizationDialog(GetSystem(), this);
        vizDialog->setAttribute(Qt::WA_DeleteOnClose);
        vizDialog->setModal(false);  // Allow interaction with main window
        vizDialog->setAttribute(Qt::WA_DeleteOnClose);  // Auto-delete when closed
        vizDialog->show();
    }
}

// ========================================================================
// Partial import from another model file: reactions / reaction parameters,
// or sources. The other file is parsed with Script (same parser as File >
// Open) and only the selected "create" commands are executed on the open
// system, so the objects are built exactly as they would be when loading.
// ========================================================================

#include <QSet>

namespace
{
    // Splits "file.csv [mg/L]" into "file.csv" and " [mg/L]"
    QString splitUnitSuffix(const QString &value, QString *suffix)
    {
        static const QRegularExpression re("^(.*?)(\\s*\\[[^\\]]*\\])$");
        QRegularExpressionMatch m = re.match(value);
        if (m.hasMatch())
        {
            *suffix = m.captured(2);
            return m.captured(1).trimmed();
        }
        suffix->clear();
        return value.trimmed();
    }

    // A value that names an existing file relative to baseDir becomes an
    // absolute path; anything else is returned unchanged.
    QString absolutizeFileValue(const QString &value, const QString &baseDir)
    {
        QString suffix;
        QString core = splitUnitSuffix(value, &suffix);
        if (core.isEmpty() || baseDir.isEmpty() || QFileInfo(core).isAbsolute())
            return value;
        QFileInfo fi(QDir(baseDir), core);
        if (fi.exists() && fi.isFile())
            return QDir::cleanPath(fi.absoluteFilePath()) + suffix;
        return value;
    }

    // Identifiers used as variables in an expression (function calls excluded)
    QStringList expressionIdentifiers(const QString &expression)
    {
        static const QRegularExpression re("(?<![A-Za-z0-9_.])([A-Za-z_][A-Za-z0-9_]*)(?![A-Za-z0-9_]|\\s*\\()");
        QStringList out;
        QRegularExpressionMatchIterator it = re.globalMatch(expression);
        while (it.hasNext())
        {
            QString id = it.next().captured(1);
            if (!out.contains(id))
                out << id;
        }
        return out;
    }

    QString renameIdentifier(const QString &expression, const QString &from, const QString &to)
    {
        QRegularExpression re("(?<![A-Za-z0-9_.])" + QRegularExpression::escape(from) + "(?![A-Za-z0-9_])");
        QString out = expression;
        return out.replace(re, to);
    }

    QString constituentPrefix(const string &key)
    {
        size_t pos = key.find(':');
        if (pos == string::npos || pos == 0)
            return QString();
        return QString::fromStdString(key.substr(0, pos));
    }
}

void MainWindow::onImportReactions()
{
    importObjectsFromModelFile(true);
}

void MainWindow::onImportSources()
{
    importObjectsFromModelFile(false);
}

void MainWindow::importObjectsFromModelFile(bool reactions)
{
    const QString what = reactions ? tr("reactions and reaction parameters") : tr("sources");
    QString fileName = QFileDialog::getOpenFileName(this,
        reactions ? tr("Import Reactions and Reaction Parameters") : tr("Import Sources"),
        workingfolder, tr("OpenHydroQual files (*.ohq);; All files (*.*)"),
        nullptr, QFileDialog::DontUseNativeDialog);
    if (fileName.isEmpty())
        return;

    const QString importDir = QFileInfo(fileName).absolutePath();
    const QString shortName = QFileInfo(fileName).fileName();
    Script scr(fileName.toStdString());
    if (scr.CommandsCount() == 0)
    {
        QMessageBox::critical(this, tr("Import"), tr("No commands could be read from '%1'.").arg(fileName));
        return;
    }

    // ---- Scan the file ------------------------------------------------------
    QStringList fileTemplates;
    QMap<QString, int> fileConstituents;          // name -> command index
    QList<int> wanted;                            // commands to import
    QSet<QString> importedNames;
    for (int i = 0; i < scr.CommandsCount(); i++)
    {
        Command *c = scr[i];
        string kw = aquiutils::tolower(c->Keyword());
        if (kw == "addtemplate" && c->GetAssignments().count("filename"))
            fileTemplates << QString::fromStdString(c->GetAssignments().at("filename"));
        if (kw != "create" || c->Arguments().empty() || c->GetAssignments().count("name") == 0)
            continue;
        string cls = aquiutils::tolower(c->Arguments()[0]);
        QString name = QString::fromStdString(c->GetAssignments().at("name"));
        if (cls == "constituent")
            fileConstituents[name] = i;
        bool take = reactions ? (cls == "reaction" || cls == "reaction_parameter") : (cls == "source");
        if (take)
        {
            wanted << i;
            importedNames << name;
        }
    }
    if (wanted.isEmpty())
    {
        QMessageBox::information(this, tr("Import"), tr("'%1' has no %2.").arg(shortName, what));
        return;
    }
    // Reaction parameters go first so the reactions that use them find them.
    std::stable_sort(wanted.begin(), wanted.end(), [&scr](int a, int b) {
        auto rank = [&scr](int i) { return aquiutils::tolower(scr[i]->Arguments()[0]) == "reaction_parameter" ? 0 : 1; };
        return rank(a) < rank(b);
    });

    // ---- Types and templates -------------------------------------------------
    QStringList missingTypes;
    for (int i : wanted)
    {
        QString type = QString::fromStdString(scr[i]->GetAssignments()["type"]);
        if (system.GetModel(type.toStdString()) == nullptr && !missingTypes.contains(type))
            missingTypes << type;
    }
    QStringList templatesToLoad;
    if (!missingTypes.isEmpty())
    {
        for (const QString &t : fileTemplates)
        {
            bool loaded = false;
            for (const string &a : system.addedtemplates)
                if (aquiutils::GetOnlyFileName(a) == aquiutils::GetOnlyFileName(t.toStdString()))
                    loaded = true;
            if (!loaded)
                templatesToLoad << t;
        }
        QString msg = tr("This model has no object type(s): %1.").arg(missingTypes.join(", "));
        if (!templatesToLoad.isEmpty())
        {
            msg += "\n\n" + tr("'%1' loads these templates/plugins that this model has not loaded:\n%2\n\nLoad them now?")
                               .arg(shortName, templatesToLoad.join("\n"));
            QMessageBox::StandardButton b = QMessageBox::question(this, tr("Templates needed"), msg,
                QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel, QMessageBox::Yes);
            if (b == QMessageBox::Cancel)
                return;
            if (b == QMessageBox::No)
                templatesToLoad.clear();
        }
        else
        {
            msg += "\n\n" + tr("Objects of these types will be skipped. Add the plugin that defines them and import again.");
            if (QMessageBox::warning(this, tr("Templates needed"), msg, QMessageBox::Ok | QMessageBox::Cancel) == QMessageBox::Cancel)
                return;
        }
    }

    // ---- Constituents the imported objects refer to ---------------------------
    QSet<QString> knownParams;
    for (unsigned int i = 0; i < system.ReactionParametersCount(); i++)
        knownParams << QString::fromStdString(system.reactionparameter(i)->GetName());
    for (int i : wanted)
        if (aquiutils::tolower(scr[i]->Arguments()[0]) == "reaction_parameter")
            knownParams << QString::fromStdString(scr[i]->GetAssignments()["name"]);

    QStringList constituentsFromFile;   // missing here, defined in the file
    QStringList constituentsMissing;    // missing here and not in the file
    QMap<QString, QStringList> unresolvedIds; // object -> names nothing defines
    auto noteConstituent = [&](const QString &c) {
        if (system.constituent(c.toStdString()) != nullptr)
            return;
        if (fileConstituents.contains(c))
        {
            if (!constituentsFromFile.contains(c))
                constituentsFromFile << c;
        }
        else if (!constituentsMissing.contains(c))
            constituentsMissing << c;
    };
    for (int i : wanted)
    {
        const map<string, string> &as = scr[i]->GetAssignments();
        for (const auto &kv : as)
        {
            QString c = constituentPrefix(kv.first);
            if (!c.isEmpty())
                noteConstituent(c);
        }
        // Reaction expressions: the rate and the stoichiometric coefficients
        QString exprs;
        bool isReaction = aquiutils::tolower(scr[i]->Arguments()[0]) == "reaction";
        for (const auto &kv : as)
            if (isReaction && (kv.first == "rate_expression" || !constituentPrefix(kv.first).isEmpty()))
                exprs += " " + QString::fromStdString(kv.second);
        if (!exprs.isEmpty())
        {
            for (const QString &id : expressionIdentifiers(exprs))
            {
                if (fileConstituents.contains(id) || system.constituent(id.toStdString()) != nullptr)
                {
                    noteConstituent(id);
                    continue;
                }
                if (knownParams.contains(id))
                    continue;
                // Block/link quantities (e.g. temperature, Storage) are legal in rate expressions
                bool isQuantity = false;
                for (auto &m : *system.GetMetaModel())
                    if (m.second.Count(id.toStdString()) > 0)
                    {
                        isQuantity = true;
                        break;
                    }
                if (!isQuantity)
                    if (!unresolvedIds[QString::fromStdString(as.at("name"))].contains(id))
                        unresolvedIds[QString::fromStdString(as.at("name"))] << id;
            }
        }
    }
    bool importConstituents = false;
    if (!constituentsFromFile.isEmpty())
    {
        QMessageBox::StandardButton b = QMessageBox::question(this, tr("Constituents needed"),
            tr("The imported %1 refer to constituent(s) this model does not have:\n%2\n\n"
               "They are defined in '%3'. Import them too?\n\n"
               "Yes: import them.\nNo: leave them out; stoichiometric coefficients and other properties for them are dropped and listed in the log.")
                .arg(what, constituentsFromFile.join(", "), shortName),
            QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel, QMessageBox::Yes);
        if (b == QMessageBox::Cancel)
            return;
        importConstituents = (b == QMessageBox::Yes);
    }
    QSet<QString> willHaveConstituent;
    for (unsigned int i = 0; i < system.ConstituentsCount(); i++)
        willHaveConstituent << QString::fromStdString(system.constituent(i)->GetName());
    if (importConstituents)
        for (const QString &c : constituentsFromFile)
            willHaveConstituent << c;

    // ---- Name clashes -------------------------------------------------------------
    QStringList clashes;
    for (int i : wanted)
    {
        QString name = QString::fromStdString(scr[i]->GetAssignments()["name"]);
        if (system.object(name.toStdString()) != nullptr)
            clashes << name;
    }
    if (importConstituents)
        for (const QString &c : constituentsFromFile)
            if (system.object(c.toStdString()) != nullptr)
                clashes << c;   // a non-constituent object already uses the name
    enum class ClashMode { Skip, Overwrite, Rename } clashMode = ClashMode::Skip;
    if (!clashes.isEmpty())
    {
        QMessageBox box(QMessageBox::Question, tr("Name clashes"),
            tr("These names already exist in this model:\n%1\n\nWhat should be done with the imported objects that have them?").arg(clashes.join(", ")),
            QMessageBox::NoButton, this);
        QPushButton *skipBtn = box.addButton(tr("Skip them"), QMessageBox::AcceptRole);
        QPushButton *overwriteBtn = box.addButton(tr("Overwrite existing"), QMessageBox::AcceptRole);
        QPushButton *renameBtn = box.addButton(tr("Import with new names"), QMessageBox::AcceptRole);
        box.addButton(QMessageBox::Cancel);
        box.setDefaultButton(skipBtn);
        box.setInformativeText(tr("Overwrite copies the imported property values onto the existing object of the same kind. "
                                  "New names get an \"_imported\" suffix; renamed reaction parameters are renamed in the imported rate and stoichiometry expressions too."));
        box.exec();
        if (box.clickedButton() == skipBtn) clashMode = ClashMode::Skip;
        else if (box.clickedButton() == overwriteBtn) clashMode = ClashMode::Overwrite;
        else if (box.clickedButton() == renameBtn) clashMode = ClashMode::Rename;
        else return;
    }
    QMap<QString, QString> renames;
    if (clashMode == ClashMode::Rename)
        for (const QString &n : clashes)
        {
            QString candidate = n + "_imported";
            for (int k = 2; system.object(candidate.toStdString()) != nullptr || importedNames.contains(candidate) || renames.values().contains(candidate); k++)
                candidate = n + "_imported" + QString::number(k);
            renames[n] = candidate;
        }

    // ---- Apply (one undo step) --------------------------------------------------------
    undoData.SetActiveSystem(&system);
    LogWindow->AppendBlue(tr("Importing %1 from '%2'").arg(what, fileName));
    QStringList added, overwritten, skipped, failed, dropped;

    bool templatesChanged = false;
    for (const QString &t : templatesToLoad)
    {
        string fn = t.toStdString();
        bool ok = system.AppendQuanTemplate(fn)
               || system.AppendQuanTemplate(system.DefaultTemplatePath() + aquiutils::GetOnlyFileName(fn))
               || system.AppendQuanTemplate((importDir + "/" + QString::fromStdString(aquiutils::GetOnlyFileName(fn))).toStdString());
        if (ok)
        {
            templatesChanged = true;
            LogWindow->AppendBlue(tr("Template '%1' was loaded").arg(t));
        }
        else
            LogError(tr("Template '%1' could not be found; objects that need it are skipped").arg(t));
    }
    if (templatesChanged)
        system.AddConstituentRelatePropertiestoMetalModel();

    // Copy of a command with renames, absolute file paths and dropped constituent keys applied
    auto prepare = [&](int idx, QString *objName) {
        Command cmd = *scr[idx];
        map<string, string> &as = cmd.GetAssignments();
        QString name = QString::fromStdString(as["name"]);
        if (renames.contains(name))
            as["name"] = renames[name].toStdString();
        *objName = QString::fromStdString(as["name"]);
        bool isReaction = aquiutils::tolower(cmd.Arguments()[0]) == "reaction";
        for (auto it = as.begin(); it != as.end();)
        {
            QString c = constituentPrefix(it->first);
            if (!c.isEmpty() && !willHaveConstituent.contains(c))
            {
                dropped << tr("%1: %2=%3").arg(*objName, QString::fromStdString(it->first), QString::fromStdString(it->second));
                it = as.erase(it);
                continue;
            }
            if (isReaction && (it->first == "rate_expression" || !c.isEmpty()))
            {
                QString e = QString::fromStdString(it->second);
                for (auto r = renames.constBegin(); r != renames.constEnd(); ++r)
                    e = renameIdentifier(e, r.key(), r.value());
                it->second = e.toStdString();
            }
            else if (it->first != "name" && it->first != "type")
                it->second = absolutizeFileValue(QString::fromStdString(it->second), importDir).toStdString();
            ++it;
        }
        return cmd;
    };
    auto run = [&](int idx) {
        QString objName;
        Command cmd = prepare(idx, &objName);
        string cls = aquiutils::tolower(cmd.Arguments()[0]);
        QString type = QString::fromStdString(cmd.GetAssignments()["type"]);
        QString original = QString::fromStdString(scr[idx]->GetAssignments().at("name"));
        if (system.GetModel(type.toStdString()) == nullptr)
        {
            failed << tr("%1 (type '%2' is not available)").arg(objName, type);
            return;
        }
        if (clashes.contains(original) && clashMode == ClashMode::Skip)
        {
            skipped << objName;
            return;
        }
        if (clashes.contains(original) && clashMode == ClashMode::Overwrite)
        {
            Object *existing = nullptr;
            string n = objName.toStdString();
            if (cls == "reaction") existing = system.reaction(n);
            else if (cls == "reaction_parameter") existing = system.reactionparameter(n);
            else if (cls == "source") existing = system.source(n);
            if (existing == nullptr)
            {
                failed << tr("%1 (the existing object with this name is of another kind)").arg(objName);
                return;
            }
            for (const auto &kv : cmd.GetAssignments())
                if (kv.first != "name" && kv.first != "type")
                    if (!existing->SetProperty(kv.first, kv.second, true, false))
                        LogError(tr("%1: property '%2' could not be set to '%3'").arg(objName, QString::fromStdString(kv.first), QString::fromStdString(kv.second)));
            overwritten << objName;
            return;
        }
        if (cmd.Execute(&system) && system.object(objName.toStdString()) != nullptr)
        {
            added << (renames.contains(original) ? tr("%1 (renamed from %2)").arg(objName, original) : objName);
            LogAddDelete(tr("'%1' was imported").arg(objName));
        }
        else
            failed << tr("%1 (%2)").arg(objName, QString::fromStdString(cmd.LastError()));
    };

    if (importConstituents)
        for (const QString &c : constituentsFromFile)
            run(fileConstituents[c]);
    for (int i : wanted)
        run(i);

    system.SetAllParents();
    system.SetVariableParents();
    addedtemplatefilenames = system.addedtemplates;

    // ---- Report ---------------------------------------------------------------------
    if (!skipped.isEmpty())
        LogWindow->AppendText(tr("Skipped (name already exists): %1").arg(skipped.join(", ")));
    if (!overwritten.isEmpty())
        LogWindow->AppendText(tr("Overwritten: %1").arg(overwritten.join(", ")));
    for (const QString &f : failed)
        LogError(tr("Not imported: %1").arg(f));
    for (const QString &d : dropped)
        LogError(tr("Dropped (constituent not in model): %1").arg(d));
    if (!importConstituents && !constituentsFromFile.isEmpty())
        constituentsMissing += constituentsFromFile;
    if (!constituentsMissing.isEmpty())
        LogError(tr("The imported objects refer to constituent(s) this model does not have: %1").arg(constituentsMissing.join(", ")));
    for (auto u = unresolvedIds.constBegin(); u != unresolvedIds.constEnd(); ++u)
        LogError(tr("%1: expressions use name(s) nothing in the model defines: %2").arg(u.key(), u.value().join(", ")));

    bool changed = !added.isEmpty() || !overwritten.isEmpty() || templatesChanged;
    if (changed)
    {
        if (templatesChanged)
        {
            ui->mainToolBar->clear();
            BuildObjectsToolBar();
            ReCreateObjectsMenu();
        }
        PopulatePropertyTable(nullptr);
        dView->DeleteAllItems();
        RecreateGraphicItemsFromSystem(false);
        RefreshTreeView();
        AddStatetoUndoData();
    }

    QString summary = tr("Imported %1 object(s) from '%2'.").arg(added.size()).arg(shortName);
    if (!added.isEmpty()) summary += "\n\n" + tr("Added: %1").arg(added.join(", "));
    if (!overwritten.isEmpty()) summary += "\n" + tr("Overwritten: %1").arg(overwritten.join(", "));
    if (!skipped.isEmpty()) summary += "\n" + tr("Skipped (name exists): %1").arg(skipped.join(", "));
    int problems = failed.size() + dropped.size() + unresolvedIds.size() + (constituentsMissing.isEmpty() ? 0 : 1);
    if (problems > 0)
    {
        summary += "\n\n" + tr("%1 problem(s) were found; see the log window.").arg(problems);
        QMessageBox::warning(this, tr("Import"), summary);
    }
    else
        QMessageBox::information(this, tr("Import"), summary);
}

void MainWindow::onExportSources()
{
    if (system.SourcesCount() == 0)
    {
        QMessageBox::information(this, tr("Export Sources"), tr("This model has no sources."));
        return;
    }
    QString fileName = QFileDialog::getSaveFileName(this, tr("Export Sources"), workingfolder,
        tr("OpenHydroQual files (*.ohq)"), nullptr, QFileDialog::DontUseNativeDialog);
    if (fileName.isEmpty())
        return;
    if (!fileName.toLower().endsWith(".ohq"))
        fileName += ".ohq";
    QFile file(fileName);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
    {
        QMessageBox::critical(this, tr("Export Sources"), tr("'%1' could not be written.").arg(fileName));
        return;
    }
    // Relative file names are made absolute so the export works from any folder.
    QString modelDir = QString::fromStdString(system.GetWorkingFolder());
    QTextStream out(&file);
    if (!maintemplatefilename.empty())
        out << "loadtemplate; filename = " << QString::fromStdString(maintemplatefilename) << "\n";
    for (const string &t : system.addedtemplates)
        out << "addtemplate; filename = " << QString::fromStdString(t) << "\n";
    for (unsigned int i = 0; i < system.SourcesCount(); i++)
    {
        Command cmd(string("create source;") + system.source(i)->toCommand());
        QStringList parts;
        for (const auto &kv : cmd.GetAssignments())
        {
            QString v = QString::fromStdString(kv.second);
            if (kv.first != "name" && kv.first != "type")
                v = absolutizeFileValue(v, modelDir);
            parts << QString::fromStdString(kv.first) + "=" + v;
        }
        out << "create source;" << parts.join(",") << "\n";
    }
    file.close();
    LogWindow->AppendBlue(tr("%1 source(s) were exported to '%2'").arg(system.SourcesCount()).arg(fileName));
}
