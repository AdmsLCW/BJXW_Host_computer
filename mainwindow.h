#pragma once

#include <QMainWindow>
#include <QSerialPort>
#include <QTimer>
#include <QVector>

class QComboBox;
class QLineEdit;
class QPushButton;
class QPlainTextEdit;
class QSpinBox;
class QTableWidget;
class QLabel;

class MainWindow final : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);

private slots:
    void refreshPorts();
    void togglePort();
    void readOne();
    void writeOne();
    void readRange();
    void writeRange();
    void readAll();
    void writeAll();
    void exportResults();
    void onReadyRead();
    void onTimeout();

private:
    enum class Operation { None, ReadOne, WriteOne, ReadRange, WriteRange };
    struct Request { quint16 address; quint32 value; bool write; };

    void setupUi();
    void appendLog(const QString &message);
    void setBusy(bool busy);
    bool parseHex16(const QLineEdit *edit, quint16 *value, const QString &name, bool enforceHistRange = true) const;
    bool parseHex32(const QLineEdit *edit, quint32 *value, const QString &name) const;
    bool makeRange(const QLineEdit *startEdit, const QLineEdit *endEdit, QVector<quint16> *addresses) const;
    bool makeAllRange(QVector<quint16> *addresses) const;
    QByteArray makeFrame(quint8 cmd, const QByteArray &data) const;
    static quint16 crc16Modbus(const QByteArray &data);
    void start(Operation operation, const QVector<Request> &requests);
    void sendNext();
    void finish(const QString &message, bool failed = false);
    bool consumeFrame(const QByteArray &frame);
    void addResult(quint16 address, quint32 expected, quint32 actual, const QString &state);

    QSerialPort serial_;
    QTimer timeout_;
    QByteArray rxBuffer_;
    QVector<Request> queue_;
    int queueIndex_ = 0;
    Operation operation_ = Operation::None;
    int failedCount_ = 0;

    QComboBox *portBox_ = nullptr;
    QComboBox *baudBox_ = nullptr;
    QPushButton *openButton_ = nullptr;
    QLineEdit *readAddress_ = nullptr;
    QLineEdit *readValueDisplay_ = nullptr;
    QLineEdit *writeAddress_ = nullptr;
    QLineEdit *writeValue_ = nullptr;
    QLineEdit *rangeStart_ = nullptr;
    QLineEdit *rangeEnd_ = nullptr;
    QSpinBox *stepSpin_ = nullptr;
    QSpinBox *ramSizeSpin_ = nullptr;
    QLineEdit *rangeValue_ = nullptr;
    QLineEdit *allWriteValue_ = nullptr;
    QPushButton *readButton_ = nullptr;
    QPushButton *writeButton_ = nullptr;
    QPushButton *rangeReadButton_ = nullptr;
    QPushButton *rangeWriteButton_ = nullptr;
    QPushButton *readAllButton_ = nullptr;
    QPushButton *writeAllButton_ = nullptr;
    QPushButton *exportButton_ = nullptr;
    QTableWidget *resultTable_ = nullptr;
    QPlainTextEdit *log_ = nullptr;
    QLabel *status_ = nullptr;
};
