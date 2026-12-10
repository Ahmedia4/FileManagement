#include "mainwindow.h"
#include "ui_mainwindow.h"

#include <QColor>
#include <QGraphicsDropShadowEffect>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMap>
#include <QMessageBox>
#include <QPair>
#include <QPushButton>
#include <QStatusBar>
#include <QTableWidget>
#include <QTimer>

#include <algorithm>
#include <chrono>
#include <ctime>
#include <fstream>
#include <initializer_list>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>

namespace {

// Unicode-safe conversions (keeps Arabic / non-ASCII names working on every OS)
QString toQ(const fs::path& p) { return QString::fromStdU16String(p.u16string()); }
fs::path toP(const QString& s) { return fs::path(s.toStdU16String()); }

// Convert file_time_type to a readable string
QString formatFileTime(const fs::file_time_type& ftime) {
    auto sctp = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
        ftime - fs::file_time_type::clock::now() + std::chrono::system_clock::now());
    std::time_t cftime = std::chrono::system_clock::to_time_t(sctp);

    std::tm tm_info{};
#ifdef _WIN32
    localtime_s(&tm_info, &cftime);
#else
    localtime_r(&cftime, &tm_info);
#endif

    std::ostringstream oss;
    oss << std::put_time(&tm_info, "%Y-%m-%d %H:%M:%S");
    return QString::fromStdString(oss.str());
}

// Format byte sizes into human-readable units
QString formatSize(uintmax_t bytes) {
    const char* units[] = {"B", "KB", "MB", "GB", "TB"};
    int unitIndex = 0;
    double size = static_cast<double>(bytes);

    while (size >= 1024.0 && unitIndex < 4) {
        size /= 1024.0;
        unitIndex++;
    }

    std::ostringstream oss;
    oss << std::fixed << std::setprecision(2) << size << " " << units[unitIndex];
    return QString::fromStdString(oss.str());
}

const char* kHeadStyle = "color:#7a93b3; font-size:11px;";

} // namespace

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent), ui(new Ui::MainWindow), currentPath_(fs::current_path()) {
    // The whole layout and the glass styling live in mainwindow.ui.
    ui->setupUi(this);

    pathEdit_ = ui->pathEdit;
    table_ = ui->table;

    // ---- Table setup ----
    auto* hh = table_->horizontalHeader();
    hh->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    hh->setStretchLastSection(false);
    hh->setSectionResizeMode(0, QHeaderView::Stretch);
    for (int c = 1; c <= 4; ++c) hh->setSectionResizeMode(c, QHeaderView::Fixed);
    table_->setColumnWidth(1, 120);
    table_->setColumnWidth(2, 110);
    table_->setColumnWidth(3, 170);
    table_->setColumnWidth(4, 130);
    table_->verticalHeader()->setDefaultSectionSize(54);
    table_->setFrameShape(QFrame::NoFrame);
    table_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    // ---- Soft shadows to lift the glass cards ----
    for (QWidget* w : std::initializer_list<QWidget*>{
             ui->sidebar, ui->cardItems, ui->cardFolders, ui->cardFiles,
             ui->cardSize, ui->cardTypes, ui->cardLargest}) {
        addShadow(w);
    }

    // ---- Buttons -> slots ----
    connect(ui->btnRefresh, &QPushButton::clicked, this, &MainWindow::listDirectory);
    connect(ui->btnUp, &QPushButton::clicked, this, &MainWindow::goUp);
    connect(ui->btnInfo, &QPushButton::clicked, this, &MainWindow::showProperties);
    connect(ui->btnNewFile, &QPushButton::clicked, this, &MainWindow::createFile);
    connect(ui->btnNewFolder, &QPushButton::clicked, this, &MainWindow::createFolder);
    connect(ui->btnCopy, &QPushButton::clicked, this, &MainWindow::copyItem);
    connect(ui->btnMove, &QPushButton::clicked, this, &MainWindow::moveItem);
    connect(ui->btnRename, &QPushButton::clicked, this, &MainWindow::renameItem);
    connect(ui->btnDelete, &QPushButton::clicked, this, &MainWindow::deleteItem);

    connect(pathEdit_, &QLineEdit::returnPressed, this, &MainWindow::goToPathFromEdit);
    connect(table_, &QTableWidget::cellDoubleClicked, this, &MainWindow::onItemDoubleClicked);

    listDirectory();
}

MainWindow::~MainWindow() {
    delete ui;
}

// ---------- GUI helpers ----------

void MainWindow::addShadow(QWidget* w) {
    auto* s = new QGraphicsDropShadowEffect(w);
    s->setBlurRadius(28);
    s->setOffset(0, 6);
    s->setColor(QColor(40, 90, 150, 60));
    w->setGraphicsEffect(s);
}

// Rounded "pill" badge for the Type column (green = folder, blue = file)
QWidget* MainWindow::makeTypePill(bool isDir) {
    auto* box = new QWidget;
    auto* l = new QHBoxLayout(box);
    l->setContentsMargins(6, 12, 6, 12);

    auto* pill = new QLabel(isDir ? "Folder" : "File", box);
    pill->setAlignment(Qt::AlignCenter);
    pill->setStyleSheet(isDir
        ? "background:#c9f5d4; color:#1e8e3e; border-radius:12px; padding:3px 16px; font-weight:600;"
        : "background:#cfe3ff; color:#2a62d6; border-radius:12px; padding:3px 16px; font-weight:600;");
    l->addWidget(pill);
    l->addStretch();
    return box;
}

// Small icon buttons in the Action column: info / rename / delete
QWidget* MainWindow::makeActionCell(int row) {
    auto* box = new QWidget;
    auto* l = new QHBoxLayout(box);
    l->setContentsMargins(4, 0, 4, 0);
    l->setSpacing(2);

    auto add = [&](const QString& glyph, const QString& tip, void (MainWindow::*fn)()) {
        auto* b = new QPushButton(glyph, box);
        b->setObjectName("rowBtn");
        b->setToolTip(tip);
        b->setCursor(Qt::PointingHandCursor);
        b->setFixedSize(32, 32);
        // Deferred, because refreshing the table deletes this very button.
        connect(b, &QPushButton::clicked, this, [this, row, fn]() {
            QTimer::singleShot(0, this, [this, row, fn]() {
                table_->selectRow(row);
                (this->*fn)();
            });
        });
        l->addWidget(b);
    };
    add("👁", "Info", &MainWindow::showProperties);
    add("✎", "Rename", &MainWindow::renameItem);
    add("🗑", "Delete", &MainWindow::deleteItem);
    l->addStretch();
    return box;
}

// ---------- helpers ----------

void MainWindow::showError(const QString& msg) {
    QMessageBox::warning(this, "Error", msg);
}

void MainWindow::showInfo(const QString& msg) {
    statusBar()->showMessage(msg, 5000);
}

QString MainWindow::selectedName() const {
    int row = table_->currentRow();
    if (row < 0 || !table_->item(row, 0)) return QString();
    return table_->item(row, 0)->text();
}

// Uses the selected row if there is one, otherwise asks for a name
// (same as the original "Enter file/folder name:" prompt).
QString MainWindow::askTargetName(const QString& title, const QString& label) {
    QString name = selectedName();
    if (!name.isEmpty()) return name;
    bool ok = false;
    name = QInputDialog::getText(this, title, label, QLineEdit::Normal, "", &ok);
    return ok ? name : QString();
}

// ---------- 1. List directory ----------

void MainWindow::listDirectory() {
    pathEdit_->setText(toQ(currentPath_));
    table_->setRowCount(0);

    int dirCount = 0, fileCount = 0;
    uintmax_t totalSize = 0;
    QMap<QString, QPair<int, qulonglong>> types;          // extension -> (count, bytes)
    std::vector<std::pair<uintmax_t, QString>> largest;   // (bytes, name)

    try {
        for (const auto& entry : fs::directory_iterator(currentPath_)) {
            try {
                QString name = toQ(entry.path().filename());
                bool isDir = entry.is_directory();
                bool isFile = entry.is_regular_file();
                uintmax_t sz = isFile ? entry.file_size() : 0;
                QString sizeText = isFile ? formatSize(sz) : "-";
                QString modTime = formatFileTime(entry.last_write_time());

                int row = table_->rowCount();
                table_->insertRow(row);

                table_->setItem(row, 0, new QTableWidgetItem(name));

                auto* typeItem = new QTableWidgetItem();          // text is drawn by the pill
                typeItem->setData(Qt::UserRole, isDir ? "[DIR]" : "[FILE]");
                table_->setItem(row, 1, typeItem);
                table_->setCellWidget(row, 1, makeTypePill(isDir));

                table_->setItem(row, 2, new QTableWidgetItem(sizeText));
                table_->setItem(row, 3, new QTableWidgetItem(modTime));
                table_->setCellWidget(row, 4, makeActionCell(row));

                if (isDir) {
                    ++dirCount;
                } else {
                    ++fileCount;
                }
                if (isFile) {
                    totalSize += sz;
                    QString ext = toQ(entry.path().extension()).toLower();
                    if (ext.isEmpty()) ext = "(none)";
                    types[ext].first += 1;
                    types[ext].second += sz;
                    largest.emplace_back(sz, name);
                }
            } catch (const fs::filesystem_error&) {
                // Skip entries we are not allowed to inspect (system files etc.)
            }
        }
    } catch (const fs::filesystem_error& e) {
        showError(QString("Error reading directory: ") + e.what());
    }

    // ---- Stat cards ----
    ui->lblItemsValue->setText(QString::number(table_->rowCount()));
    ui->lblFoldersValue->setText(QString::number(dirCount));
    ui->lblFilesValue->setText(QString::number(fileCount));
    ui->lblSizeValue->setText(formatSize(totalSize));

    // ---- Top file types ----
    std::vector<std::pair<QString, QPair<int, qulonglong>>> typeList;
    for (auto it = types.begin(); it != types.end(); ++it) typeList.emplace_back(it.key(), it.value());
    std::sort(typeList.begin(), typeList.end(),
              [](const auto& a, const auto& b) { return a.second.first > b.second.first; });

    if (typeList.empty()) {
        ui->lblTopTypes->setText(QString("<span style='%1'>No files in this folder</span>").arg(kHeadStyle));
    } else {
        QString html = "<table width='100%' cellspacing='0' cellpadding='5'>";
        html += QString("<tr><td style='%1'>Extension</td><td align='right' style='%1'>Files</td>"
                        "<td align='right' style='%1'>Size</td></tr>").arg(kHeadStyle);
        for (size_t i = 0; i < typeList.size() && i < 4; ++i) {
            html += QString("<tr><td><b>%1</b></td><td align='right'>%2</td><td align='right'>%3</td></tr>")
                        .arg(typeList[i].first.toHtmlEscaped())
                        .arg(typeList[i].second.first)
                        .arg(formatSize(typeList[i].second.second));
        }
        html += "</table>";
        ui->lblTopTypes->setText(html);
    }

    // ---- Largest files ----
    std::sort(largest.begin(), largest.end(),
              [](const auto& a, const auto& b) { return a.first > b.first; });

    if (largest.empty()) {
        ui->lblLargest->setText(QString("<span style='%1'>No files in this folder</span>").arg(kHeadStyle));
    } else {
        QString html = "<table width='100%' cellspacing='0' cellpadding='5'>";
        html += QString("<tr><td style='%1'>Name</td><td align='right' style='%1'>Size</td></tr>").arg(kHeadStyle);
        for (size_t i = 0; i < largest.size() && i < 4; ++i) {
            QString nm = largest[i].second;
            if (nm.size() > 36) nm = nm.left(33) + "...";
            html += QString("<tr><td><b>%1</b></td><td align='right'>%2</td></tr>")
                        .arg(nm.toHtmlEscaped())
                        .arg(formatSize(largest[i].first));
        }
        html += "</table>";
        ui->lblLargest->setText(html);
    }

    statusBar()->showMessage(QString("%1 item(s)").arg(table_->rowCount()));
}

// ---------- 2. Change directory ----------

void MainWindow::changeDirectory(const QString& input) {
    try {
        fs::path newDir = currentPath_ / toP(input);
        if (fs::exists(newDir) && fs::is_directory(newDir)) {
            currentPath_ = fs::canonical(newDir);
        } else {
            showError("Invalid directory path.");
        }
    } catch (const fs::filesystem_error& e) {
        showError(QString("Invalid directory path.\n") + e.what());
    }
    listDirectory();
}

void MainWindow::goToPathFromEdit() {
    changeDirectory(pathEdit_->text().trimmed());
}

void MainWindow::goUp() {
    changeDirectory("..");
}

void MainWindow::onItemDoubleClicked(int row, int) {
    QTableWidgetItem* typeItem = table_->item(row, 1);
    QTableWidgetItem* nameItem = table_->item(row, 0);
    if (typeItem && nameItem && typeItem->data(Qt::UserRole).toString() == "[DIR]") {
        changeDirectory(nameItem->text());
    }
}

// ---------- 3. Properties ----------

void MainWindow::showProperties() {
    QString name = askTargetName("File/Folder Info", "Enter file/folder name:");
    if (name.isEmpty()) return;

    fs::path target = currentPath_ / toP(name);
    if (!fs::exists(target)) {
        showError("Error: Path does not exist.");
        return;
    }

    try {
        QString text;
        text += "Name:          " + toQ(target.filename()) + "\n";
        text += "Full Path:     " + toQ(fs::absolute(target)) + "\n";

        if (fs::is_directory(target)) {
            text += "Type:          Folder (Directory)\n";
        } else if (fs::is_regular_file(target)) {
            text += "Type:          File (" + toQ(target.extension()) + ")\n";
            text += "Size:          " + formatSize(fs::file_size(target)) + " (" +
                    QString::number(fs::file_size(target)) + " bytes)\n";
        } else {
            text += "Type:          Other / Symlink\n";
        }
        text += "Last Modified: " + formatFileTime(fs::last_write_time(target)) + "\n";

        QMessageBox::information(this, "Properties", text);
    } catch (const fs::filesystem_error& e) {
        showError(QString("Error fetching properties: ") + e.what());
    }
}

// ---------- 4. Create file ----------

void MainWindow::createFile() {
    bool ok = false;
    QString name = QInputDialog::getText(this, "Create File", "Enter new file name:",
                                         QLineEdit::Normal, "", &ok);
    if (!ok || name.isEmpty()) return;

    fs::path filePath = currentPath_ / toP(name);
    if (fs::exists(filePath)) {
        showError("Error: File or folder already exists with that name.");
        return;
    }

    std::ofstream file(filePath);
    if (file) {
        file.close();
        showInfo("File created successfully: " + toQ(filePath.filename()));
    } else {
        showError("Error: Could not create file.");
    }
    listDirectory();
}

// ---------- 5. Create folder ----------

void MainWindow::createFolder() {
    bool ok = false;
    QString name = QInputDialog::getText(this, "Create Folder", "Enter new folder name:",
                                         QLineEdit::Normal, "", &ok);
    if (!ok || name.isEmpty()) return;

    fs::path dirPath = currentPath_ / toP(name);
    try {
        if (fs::create_directories(dirPath)) {
            showInfo("Folder created successfully: " + toQ(dirPath.filename()));
        } else {
            showError("Folder already exists or could not be created.");
        }
    } catch (const fs::filesystem_error& e) {
        showError(QString("Error creating folder: ") + e.what());
    }
    listDirectory();
}

// ---------- 6. Copy ----------

void MainWindow::copyItem() {
    QString src = askTargetName("Copy", "Enter source name:");
    if (src.isEmpty()) return;

    bool ok = false;
    QString dst = QInputDialog::getText(this, "Copy", "Enter destination name/path:",
                                        QLineEdit::Normal, "", &ok);
    if (!ok || dst.isEmpty()) return;

    fs::path source = currentPath_ / toP(src);
    fs::path destination = currentPath_ / toP(dst);

    if (!fs::exists(source)) {
        showError("Error: Source does not exist.");
        return;
    }

    try {
        fs::copy(source, destination,
                 fs::copy_options::recursive | fs::copy_options::overwrite_existing);
        showInfo("Successfully copied to: " + toQ(destination));
    } catch (const fs::filesystem_error& e) {
        showError(QString("Error copying item: ") + e.what());
    }
    listDirectory();
}

// ---------- 7. Move ----------

void MainWindow::moveItem() {
    QString src = askTargetName("Move", "Enter source name:");
    if (src.isEmpty()) return;

    bool ok = false;
    QString dst = QInputDialog::getText(this, "Move",
                                        "Enter destination path (including filename):",
                                        QLineEdit::Normal, "", &ok);
    if (!ok || dst.isEmpty()) return;

    fs::path oldPath = currentPath_ / toP(src);
    fs::path newPath = currentPath_ / toP(dst);

    if (!fs::exists(oldPath)) {
        showError("Error: Source item does not exist.");
        return;
    }

    try {
        fs::rename(oldPath, newPath);
        showInfo("Successfully moved/renamed to: " + toQ(newPath));
    } catch (const fs::filesystem_error& e) {
        showError(QString("Error moving/renaming item: ") + e.what());
    }
    listDirectory();
}

// ---------- 8. Rename ----------

void MainWindow::renameItem() {
    QString oldName = askTargetName("Rename", "Enter current name:");
    if (oldName.isEmpty()) return;

    bool ok = false;
    QString newName = QInputDialog::getText(this, "Rename", "Enter new name:",
                                            QLineEdit::Normal, oldName, &ok);
    if (!ok || newName.isEmpty()) return;

    fs::path oldPath = currentPath_ / toP(oldName);
    fs::path newPath = currentPath_ / toP(newName);

    if (!fs::exists(oldPath)) {
        showError("Error: Source item does not exist.");
        return;
    }

    try {
        fs::rename(oldPath, newPath);
        showInfo("Successfully moved/renamed to: " + toQ(newPath));
    } catch (const fs::filesystem_error& e) {
        showError(QString("Error moving/renaming item: ") + e.what());
    }
    listDirectory();
}

// ---------- 9. Delete ----------

void MainWindow::deleteItem() {
    QString name = askTargetName("Delete", "Enter name of file/folder to delete:");
    if (name.isEmpty()) return;

    fs::path target = currentPath_ / toP(name);
    if (!fs::exists(target)) {
        showError("Error: Item does not exist.");
        return;
    }

    auto answer = QMessageBox::question(
        this, "Confirm Delete",
        "Delete \"" + name + "\"? Folders are deleted recursively and this cannot be undone.");
    if (answer != QMessageBox::Yes) return;

    try {
        uintmax_t removedCount = fs::remove_all(target);
        showInfo(QString("Successfully deleted (%1 item(s) removed).").arg(removedCount));
    } catch (const fs::filesystem_error& e) {
        showError(QString("Error deleting item: ") + e.what());
    }
    listDirectory();
}
