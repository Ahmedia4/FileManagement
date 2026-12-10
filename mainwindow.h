#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <filesystem>

class QLineEdit;
class QTableWidget;

namespace Ui {
class MainWindow;
}

namespace fs = std::filesystem;

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

private slots:
    void listDirectory();          // 1. List directory contents
    void goToPathFromEdit();       // 2. Change directory (path bar)
    void goUp();                   // 2. Change directory ('..')
    void showProperties();         // 3. Show file/folder info
    void createFile();             // 4. Create file
    void createFolder();           // 5. Create folder
    void copyItem();               // 6. Copy file/folder
    void moveItem();               // 7. Move file/folder
    void renameItem();             // 8. Rename file/folder
    void deleteItem();             // 9. Delete file/folder
    void onItemDoubleClicked(int row, int column);

private:
    void changeDirectory(const QString& input);
    QString selectedName() const;
    QString askTargetName(const QString& title, const QString& label);
    void showError(const QString& msg);
    void showInfo(const QString& msg);

    // GUI helpers
    void addShadow(QWidget* w);
    QWidget* makeTypePill(bool isDir);
    QWidget* makeActionCell(int row);

    Ui::MainWindow* ui;
    fs::path currentPath_;
    QLineEdit* pathEdit_;
    QTableWidget* table_;
};

#endif // MAINWINDOW_H
