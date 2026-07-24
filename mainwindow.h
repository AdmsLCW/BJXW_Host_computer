#pragma once

#include <QMainWindow>
#include <QSerialPort>
#include <QTimer>
#include <QVector>
#include <QHash>
#include <QElapsedTimer>

class QComboBox;
class QLineEdit;
class QPushButton;
class QPlainTextEdit;
class QSpinBox;
class QTableWidget;
class QLabel;
class QToolButton;
class QTabWidget;
class HistogramWidget;
class LineChartWidget;
class HeatmapWidget;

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
    void runMbist();
    void readRegister();
    void writeRegister();
    void readRegisterField();
    void writeRegisterField();
    void toggleHistogramStream();
    void readStaticArea();
    void writeStaticArea();
    void storeStaticArea();
    void readSpad();
    void writeSpad();
    void clearCurrentSpadPattern();
    void readSpadTsId();
    void toggleDistanceStream();
    void startHeatmapScan();
    void stopHeatmapScan();
    void exportHeatmapCsv();
    void chooseHeatmapCsvPath();
    void exportResults();
    void exportMbistXlsx();
    void onReadyRead();
    void onTimeout();

private:
    enum class Operation { None, ReadOne, WriteOne, ReadRange, WriteRange, MbistWriteOnes, MbistWriteZeros,
                           ReadRegister, WriteRegister, ReadRegisterField, WriteRegisterFieldRead, WriteRegisterFieldWrite,
                           SpadRead, SpadWrite, SpadTsId, HeatmapConfigure };
    struct RegisterField {
        QString name;
        quint16 address;
        quint8 lsb;
        quint8 msb;
        QString access;
    };
    struct Request {
        quint16 address;
        quint32 value;
        bool write;
        // DTS5024G CSR value[4] is little-endian; HIST RAM keeps its legacy display order.
        bool littleEndianValue = false;
    };
    struct MbistFault {
        quint16 address = 0;
        quint32 stuckAtZero = 0;
        quint32 stuckAtOne = 0;
        quint32 writeOneReceived = 0;
        quint32 writeZeroReceived = 0;
        bool hasWriteOneReceived = false;
        bool hasWriteZeroReceived = false;
    };
    struct MbistRecord {
        QString sn;
        QString timestamp;
        quint16 address;
        quint32 stuckAtZero;
        quint32 stuckAtOne;
        quint32 writeOneReceived;
        quint32 writeZeroReceived;
        bool hasWriteOneReceived;
        bool hasWriteZeroReceived;
    };
    struct MbistRun { QString sn; QString timestamp; int ramSize; int faultCount; };

    void setupUi();
    void appendLog(const QString &message);
    QString dataFilePath(const QString &dataType, const QString &extension) const;
    void refreshHeatmapDefaultPath();
    void setBusy(bool busy);
    bool parseHex16(const QLineEdit *edit, quint16 *value, const QString &name, bool enforceHistRange = true) const;
    bool parseHex32(const QLineEdit *edit, quint32 *value, const QString &name) const;
    bool makeRange(const QLineEdit *startEdit, const QLineEdit *endEdit, QVector<quint16> *addresses) const;
    bool makeAllRange(QVector<quint16> *addresses) const;
    QByteArray makeFrame(quint8 cmd, const QByteArray &data, quint8 channel = 0x00) const;
    static quint16 crc16Modbus(const QByteArray &data);
    void start(Operation operation, const QVector<Request> &requests);
    void startMbistPhase(bool writeOnes);
    void sendNext();
    void finish(const QString &message, bool failed = false);
    bool consumeFrame(const QByteArray &frame);
    bool consumeHistogramFrame(const QByteArray &frame);
    bool consumeVersionFrame(const QByteArray &frame);
    bool consumeSnFrame(const QByteArray &frame);
    bool consumeDistanceFrame(const QByteArray &frame);
    bool consumeHeatmapFrame(const QByteArray &frame);
    void refreshDistanceChart();
    void configureHeatmapSpad();
    void startHeatmapStream();
    void finishHeatmapPoint();
    void finishHeatmap(const QString &message, bool failed = false);
    bool consumeStaticFrame(const QByteArray &frame);
    void requestBoardVersion();
    void requestBoardSn();
    void addResult(quint16 address, quint32 expected, quint32 actual, const QString &state);
    void finalizeMbistRun();
    void beginSpadRead(bool verify);
    quint16 spadRowValue(int pattern, int row) const;
    void setSpadRowValue(int pattern, int row, quint16 value, bool mismatch = false);
    const RegisterField *selectedRegisterField() const;

    QSerialPort serial_;
    QTimer timeout_;
    QByteArray rxBuffer_;
    QVector<Request> queue_;
    int queueIndex_ = 0;
    Operation operation_ = Operation::None;
    int failedCount_ = 0;
    QString currentMbistSn_;
    QString currentMbistTimestamp_;
    QHash<quint16, MbistFault> currentMbistFaults_;
    QVector<MbistRecord> mbistRecords_;
    QVector<MbistRun> mbistRuns_;
    QVector<RegisterField> registerFields_;
    quint32 pendingFieldValue_ = 0;
    bool histogramStreaming_ = false;
    bool histogramStopPending_ = false;
    bool versionRequestPending_ = false;
    bool snRequestPending_ = false;
    bool autoReadSpadPending_ = false;
    bool autoReadStaticPending_ = false;
    quint8 staticPendingCmd_ = 0;
    QVector<quint16> histogramBins_;
    bool histogramFirstReceived_ = false;
    bool histogramSecondReceived_ = false;
    int histogramRxCount_ = 0;
    QVector<QHash<QString, double>> distanceSamples_;
    QVector<qint64> distanceFrameTimes_;
    QElapsedTimer distanceFpsClock_;
    bool distanceStreaming_ = false;
    bool distanceStopPending_ = false;
    bool heatmapStreaming_ = false;
    bool heatmapStopPending_ = false;
    bool heatmapCancelled_ = false;
    int heatmapPoint_ = 0;
    int heatmapFrames_ = 0;
    double heatmapSum_ = 0;
    QVector<double> heatmapValues_;
    bool heatmapPathCustom_ = false;
    QVector<quint16> spadExpected_;
    int spadReadIndex_ = 0;
    bool spadVerify_ = false;

    QComboBox *portBox_ = nullptr;
    QLineEdit *moduleTypeEdit_ = nullptr;
    QComboBox *baudBox_ = nullptr;
    QLabel *versionLabel_ = nullptr;
    QLabel *snLabel_ = nullptr;
    QLabel *topVersionLabel_ = nullptr;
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
    QComboBox *registerField_ = nullptr;
    QLineEdit *registerAddress_ = nullptr;
    QLineEdit *registerValue_ = nullptr;
    QLineEdit *registerReadValue_ = nullptr;
    QLineEdit *registerFieldValue_ = nullptr;
    QLineEdit *mbistSn_ = nullptr;
    QPushButton *readButton_ = nullptr;
    QPushButton *writeButton_ = nullptr;
    QPushButton *rangeReadButton_ = nullptr;
    QPushButton *rangeWriteButton_ = nullptr;
    QPushButton *readAllButton_ = nullptr;
    QPushButton *writeAllButton_ = nullptr;
    QPushButton *mbistButton_ = nullptr;
    QPushButton *exportMbistButton_ = nullptr;
    QPushButton *registerReadButton_ = nullptr;
    QPushButton *registerWriteButton_ = nullptr;
    QPushButton *registerFieldReadButton_ = nullptr;
    QPushButton *registerFieldWriteButton_ = nullptr;
    QPushButton *exportButton_ = nullptr;
    QPushButton *histogramStreamButton_ = nullptr;
    QComboBox *histogramMode_ = nullptr;
    QLabel *histogramStatus_ = nullptr;
    QLabel *histogramPeakLabel_ = nullptr;
    QPushButton *histogramResetZoomButton_ = nullptr;
    HistogramWidget *histogramView_ = nullptr;
    QPlainTextEdit *histogramLog_ = nullptr;
    QPushButton *distanceStreamButton_ = nullptr;
    QComboBox *distanceMetric_ = nullptr;
    QLabel *distanceStatus_ = nullptr;
    QLabel *distanceLatest_ = nullptr;
    QLabel *distanceFps_ = nullptr;
    LineChartWidget *distanceChart_ = nullptr;
    QPushButton *heatmapStartButton_ = nullptr;
    QPushButton *heatmapStopButton_ = nullptr;
    QPushButton *heatmapExportButton_ = nullptr;
    QPushButton *heatmapPathButton_ = nullptr;
    QSpinBox *heatmapFramesSpin_ = nullptr;
    QComboBox *heatmapMetric_ = nullptr;
    QLabel *heatmapStatus_ = nullptr;
    QLineEdit *heatmapPathEdit_ = nullptr;
    HeatmapWidget *heatmapView_ = nullptr;
    QPlainTextEdit *staticAreaEdit_ = nullptr;
    QPlainTextEdit *staticLog_ = nullptr;
    QPushButton *staticReadButton_ = nullptr;
    QPushButton *staticWriteButton_ = nullptr;
    QPushButton *staticStoreButton_ = nullptr;
    QLabel *spadTsIdLabel_ = nullptr;
    QPushButton *spadReadButton_ = nullptr;
    QPushButton *spadWriteButton_ = nullptr;
    QPushButton *spadClearButton_ = nullptr;
    QTabWidget *spadPatternTabs_ = nullptr;
    QPushButton *spadTsIdButton_ = nullptr;
    QPlainTextEdit *spadLog_ = nullptr;
    QVector<QToolButton *> spadCells_;
    QVector<QLabel *> spadCountLabels_;
    QTableWidget *resultTable_ = nullptr;
    QPlainTextEdit *log_ = nullptr;
    QPlainTextEdit *registerLog_ = nullptr;
    QLabel *status_ = nullptr;
    QLabel *registerStatus_ = nullptr;
};
