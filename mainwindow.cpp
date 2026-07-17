#include "mainwindow.h"

#include <QComboBox>
#include <QDateTime>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSerialPortInfo>
#include <QSpinBox>
#include <QStatusBar>
#include <QTableWidget>
#include <QTextStream>
#include <QVBoxLayout>

namespace {
constexpr quint8 kHead = 0xA5;
constexpr quint8 kDeviceId = 0x09;
constexpr quint8 kDeviceType = 0x20;
constexpr quint8 kChannel = 0x00;
constexpr quint8 kReadCmd = 0x04;
constexpr quint8 kWriteCmd = 0x03;
constexpr int kMaxHistAddress = 0x07FF; // 2 KiB, offset in bytes.
constexpr int kDefaultRamSize = 2048;
constexpr int kTimeoutMs = 1000;

QString hex(quint32 value, int width) {
    return QString("0x%1").arg(value, width, 16, QLatin1Char('0')).toUpper();
}
}

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent) {
    setupUi();
    timeout_.setSingleShot(true);
    connect(&serial_, &QSerialPort::readyRead, this, &MainWindow::onReadyRead);
    connect(&timeout_, &QTimer::timeout, this, &MainWindow::onTimeout);
    connect(&serial_, &QSerialPort::errorOccurred, this, [this](QSerialPort::SerialPortError error) {
        if (error != QSerialPort::NoError)
            appendLog(QString("串口错误：%1").arg(serial_.errorString()));
    });
    refreshPorts();
}

void MainWindow::setupUi() {
    auto *central = new QWidget(this);
    auto *layout = new QVBoxLayout(central);
    layout->setContentsMargins(16, 16, 16, 12);
    layout->setSpacing(12);
    central->setStyleSheet(R"(
        QWidget { background: #F5F5F7; color: #1D1D1F; font-family: "SF Pro Text", "Helvetica Neue", sans-serif; font-size: 13px; }
        QGroupBox { font-weight: 600; font-size: 14px; background: #FFFFFF; border: 1px solid #D2D2D7; border-radius: 10px; margin-top: 12px; padding: 15px 12px 11px; }
        QGroupBox::title { subcontrol-origin: margin; left: 12px; padding: 0 4px; color: #1D1D1F; }
        QLabel { background: transparent; color: #424245; }
        QLineEdit, QComboBox, QSpinBox { min-height: 28px; padding: 2px 8px; background: #FFFFFF; border: 1px solid #C7C7CC; border-radius: 6px; selection-background-color: #007AFF; }
        QLineEdit:focus, QComboBox:focus, QSpinBox:focus { border: 2px solid #007AFF; }
        QLineEdit:read-only { background: #F2F2F7; color: #007AFF; font-weight: 600; }
        QPushButton { min-height: 29px; padding: 2px 13px; background: #FFFFFF; border: 1px solid #C7C7CC; border-radius: 6px; color: #007AFF; font-weight: 500; }
        QPushButton:hover { background: #F2F2F7; }
        QPushButton:pressed { background: #E5E5EA; }
        QPushButton[primary="true"] { background: #007AFF; border-color: #007AFF; color: white; }
        QPushButton[primary="true"]:hover { background: #0071E3; border-color: #0071E3; }
        QPushButton[primary="true"]:pressed { background: #0062C4; }
        QPushButton:disabled { color: #AEAEB2; border-color: #D1D1D6; background: #F2F2F7; }
        QTableWidget { background: #FFFFFF; alternate-background-color: #F9F9FB; border: 1px solid #D2D2D7; border-radius: 8px; gridline-color: #E5E5EA; selection-background-color: #D9ECFF; selection-color: #1D1D1F; }
        QHeaderView::section { background: #F2F2F7; color: #6E6E73; padding: 7px; border: none; border-bottom: 1px solid #D2D2D7; font-weight: 600; }
        QPlainTextEdit { background: #1C1C1E; color: #E5E5EA; border: none; border-radius: 8px; padding: 8px; font-family: "SF Mono", Menlo, monospace; font-size: 12px; }
        QStatusBar { background: #F5F5F7; color: #6E6E73; }
    )");

    auto *serialGroup = new QGroupBox("串口", central);
    auto *serialLayout = new QGridLayout(serialGroup);
    portBox_ = new QComboBox(serialGroup);
    baudBox_ = new QComboBox(serialGroup);
    baudBox_->addItems({"921600", "115200", "460800"});
    auto *refresh = new QPushButton("刷新", serialGroup);
    openButton_ = new QPushButton("打开串口", serialGroup);
    openButton_->setProperty("primary", true);
    serialLayout->addWidget(new QLabel("端口:"), 0, 0);
    serialLayout->addWidget(portBox_, 0, 1);
    serialLayout->addWidget(refresh, 0, 2);
    serialLayout->addWidget(new QLabel("波特率:"), 0, 3);
    serialLayout->addWidget(baudBox_, 0, 4);
    serialLayout->addWidget(openButton_, 0, 5);
    layout->addWidget(serialGroup);
    connect(refresh, &QPushButton::clicked, this, &MainWindow::refreshPorts);
    connect(openButton_, &QPushButton::clicked, this, &MainWindow::togglePort);

    auto *oneGroup = new QGroupBox("单地址操作（支持 0x0000 ~ 0xFFFF，不受 2 KiB 范围限制）", central);
    auto *oneLayout = new QGridLayout(oneGroup);
    readAddress_ = new QLineEdit("0000", oneGroup);
    writeAddress_ = new QLineEdit("0000", oneGroup);
    writeValue_ = new QLineEdit("00000000", oneGroup);
    readAddress_->setPlaceholderText("例如 00F4");
    readValueDisplay_ = new QLineEdit(oneGroup);
    readValueDisplay_->setObjectName("readValueDisplay");
    readValueDisplay_->setReadOnly(true);
    readValueDisplay_->setPlaceholderText("读取结果显示在这里");
    writeAddress_->setPlaceholderText("例如 00F4");
    writeValue_->setPlaceholderText("例如 12345678");
    readButton_ = new QPushButton("读取", oneGroup);
    writeButton_ = new QPushButton("写入并校验", oneGroup);
    writeButton_->setProperty("primary", true);
    oneLayout->addWidget(new QLabel("读取地址:"), 0, 0);
    oneLayout->addWidget(readAddress_, 0, 1);
    oneLayout->addWidget(readButton_, 0, 2);
    oneLayout->addWidget(new QLabel("读取值:"), 0, 3);
    oneLayout->addWidget(readValueDisplay_, 0, 4);
    oneLayout->addWidget(new QLabel("写入地址:"), 1, 0);
    oneLayout->addWidget(writeAddress_, 1, 1);
    oneLayout->addWidget(new QLabel("写入值:"), 1, 2);
    oneLayout->addWidget(writeValue_, 1, 3);
    oneLayout->addWidget(writeButton_, 1, 4);
    layout->addWidget(oneGroup);
    connect(readButton_, &QPushButton::clicked, this, &MainWindow::readOne);
    connect(writeButton_, &QPushButton::clicked, this, &MainWindow::writeOne);

    auto *rangeGroup = new QGroupBox("批量操作（每次读/写 4 字节；写入后逐项回读校验）", central);
    auto *rangeLayout = new QGridLayout(rangeGroup);
    rangeStart_ = new QLineEdit("0000", rangeGroup);
    rangeEnd_ = new QLineEdit("0000", rangeGroup);
    stepSpin_ = new QSpinBox(rangeGroup);
    stepSpin_->setRange(1, 1024);
    stepSpin_->setValue(4);
    stepSpin_->setPrefix("0x");
    rangeValue_ = new QLineEdit("00000000", rangeGroup);
    rangeReadButton_ = new QPushButton("连续读取", rangeGroup);
    rangeWriteButton_ = new QPushButton("批量写入并校验", rangeGroup);
    rangeWriteButton_->setProperty("primary", true);
    rangeLayout->addWidget(new QLabel("起始地址:"), 0, 0);
    rangeLayout->addWidget(rangeStart_, 0, 1);
    rangeLayout->addWidget(new QLabel("结束地址:"), 0, 2);
    rangeLayout->addWidget(rangeEnd_, 0, 3);
    rangeLayout->addWidget(new QLabel("步长(字节):"), 0, 4);
    rangeLayout->addWidget(stepSpin_, 0, 5);
    rangeLayout->addWidget(rangeReadButton_, 0, 6);
    rangeLayout->addWidget(new QLabel("批量写入值:"), 1, 0);
    rangeLayout->addWidget(rangeValue_, 1, 1);
    rangeLayout->addWidget(rangeWriteButton_, 1, 2, 1, 2);
    layout->addWidget(rangeGroup);
    connect(rangeReadButton_, &QPushButton::clicked, this, &MainWindow::readRange);
    connect(rangeWriteButton_, &QPushButton::clicked, this, &MainWindow::writeRange);

    auto *allGroup = new QGroupBox("一键全量操作", central);
    auto *allLayout = new QGridLayout(allGroup);
    ramSizeSpin_ = new QSpinBox(allGroup);
    ramSizeSpin_->setRange(4, kMaxHistAddress + 1);
    ramSizeSpin_->setSingleStep(4);
    ramSizeSpin_->setValue(kDefaultRamSize);
    ramSizeSpin_->setSuffix(" 字节");
    allWriteValue_ = new QLineEdit("00000000", allGroup);
    allWriteValue_->setPlaceholderText("例如 00000001");
    readAllButton_ = new QPushButton("全部读取", allGroup);
    writeAllButton_ = new QPushButton("全部写入并校验", allGroup);
    writeAllButton_->setProperty("primary", true);
    allLayout->addWidget(new QLabel("RAM 大小:"), 0, 0);
    allLayout->addWidget(ramSizeSpin_, 0, 1);
    allLayout->addWidget(new QLabel("（从 0x0000 起，每 4 字节读/写一个值）"), 0, 2);
    allLayout->addWidget(readAllButton_, 0, 3);
    allLayout->addWidget(new QLabel("全部写入值:"), 1, 0);
    allLayout->addWidget(allWriteValue_, 1, 1);
    allLayout->addWidget(writeAllButton_, 1, 3);
    layout->addWidget(allGroup);
    connect(readAllButton_, &QPushButton::clicked, this, &MainWindow::readAll);
    connect(writeAllButton_, &QPushButton::clicked, this, &MainWindow::writeAll);

    resultTable_ = new QTableWidget(0, 4, central);
    resultTable_->setHorizontalHeaderLabels({"地址", "期望值", "读取值", "结果"});
    resultTable_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    resultTable_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    resultTable_->setAlternatingRowColors(true);
    resultTable_->verticalHeader()->setVisible(false);
    layout->addWidget(resultTable_, 1);
    exportButton_ = new QPushButton("导出结果为 TXT", central);
    layout->addWidget(exportButton_);
    connect(exportButton_, &QPushButton::clicked, this, &MainWindow::exportResults);

    log_ = new QPlainTextEdit(central);
    log_->setReadOnly(true);
    log_->setMaximumBlockCount(2000);
    log_->setPlaceholderText("运行日志会显示在这里...");
    layout->addWidget(log_, 1);
    setCentralWidget(central);
    status_ = new QLabel("未连接", this);
    statusBar()->addWidget(status_);
    resize(900, 760);
    setWindowTitle("DTS6005 HIST RAM 工具");
}

void MainWindow::appendLog(const QString &message) {
    log_->appendPlainText(QString("[%1] %2").arg(QDateTime::currentDateTime().toString("HH:mm:ss.zzz"), message));
}

void MainWindow::refreshPorts() {
    const QString selected = portBox_->currentData().toString();
    portBox_->clear();
    for (const QSerialPortInfo &info : QSerialPortInfo::availablePorts())
        portBox_->addItem(QString("%1 (%2)").arg(info.portName(), info.description()), info.portName());
    const int index = portBox_->findData(selected);
    if (index >= 0) portBox_->setCurrentIndex(index);
    appendLog(QString("发现 %1 个串口").arg(portBox_->count()));
}

void MainWindow::togglePort() {
    if (serial_.isOpen()) {
        serial_.close();
        openButton_->setText("打开串口");
        status_->setText("未连接");
        appendLog("串口已关闭");
        return;
    }
    if (portBox_->currentData().toString().isEmpty()) {
        QMessageBox::warning(this, "无法打开", "没有可用串口。");
        return;
    }
    serial_.setPortName(portBox_->currentData().toString());
    serial_.setBaudRate(baudBox_->currentText().toInt());
    serial_.setDataBits(QSerialPort::Data8);
    serial_.setParity(QSerialPort::NoParity);
    serial_.setStopBits(QSerialPort::OneStop);
    serial_.setFlowControl(QSerialPort::NoFlowControl);
    if (!serial_.open(QIODevice::ReadWrite)) {
        QMessageBox::critical(this, "打开失败", serial_.errorString());
        appendLog(QString("打开失败：%1").arg(serial_.errorString()));
        return;
    }
    openButton_->setText("关闭串口");
    status_->setText(QString("已连接 %1 @ %2").arg(serial_.portName(), baudBox_->currentText()));
    appendLog(status_->text());
}

bool MainWindow::parseHex16(const QLineEdit *edit, quint16 *value, const QString &name, bool enforceHistRange) const {
    bool ok = false;
    QString text = edit->text().trimmed();
    text.remove("0x", Qt::CaseInsensitive);
    const uint result = text.toUInt(&ok, 16);
    if (!ok || result > 0xFFFF || (enforceHistRange && result > kMaxHistAddress)) {
        const QString range = enforceHistRange ? "0000 ~ 07FF" : "0000 ~ FFFF";
        QMessageBox::warning(const_cast<MainWindow *>(this), "输入错误", name + "必须是 " + range + " 的十六进制地址。");
        return false;
    }
    *value = static_cast<quint16>(result);
    return true;
}

bool MainWindow::parseHex32(const QLineEdit *edit, quint32 *value, const QString &name) const {
    bool ok = false;
    QString text = edit->text().trimmed();
    text.remove("0x", Qt::CaseInsensitive);
    const quint64 result = text.toULongLong(&ok, 16);
    if (!ok || result > 0xFFFFFFFFull) {
        QMessageBox::warning(const_cast<MainWindow *>(this), "输入错误", name + "必须是 8 位以内的十六进制数。");
        return false;
    }
    *value = static_cast<quint32>(result);
    return true;
}

bool MainWindow::makeRange(const QLineEdit *startEdit, const QLineEdit *endEdit, QVector<quint16> *addresses) const {
    quint16 start = 0, end = 0;
    if (!parseHex16(startEdit, &start, "起始地址") || !parseHex16(endEdit, &end, "结束地址")) return false;
    if (start > end) {
        QMessageBox::warning(const_cast<MainWindow *>(this), "输入错误", "起始地址不能大于结束地址。");
        return false;
    }
    const int step = stepSpin_->value();
    if (end - start < 3) {
        QMessageBox::warning(const_cast<MainWindow *>(this), "输入错误", "范围至少应容纳一个 4 字节值。");
        return false;
    }
    addresses->clear();
    for (int address = start; address + 3 <= end; address += step)
        addresses->append(static_cast<quint16>(address));
    if (addresses->isEmpty()) return false;
    return true;
}

bool MainWindow::makeAllRange(QVector<quint16> *addresses) const {
    const int ramSize = ramSizeSpin_->value();
    addresses->clear();
    addresses->reserve(ramSize / 4);
    for (int address = 0; address + 3 < ramSize; address += 4)
        addresses->append(static_cast<quint16>(address));
    return !addresses->isEmpty();
}

quint16 MainWindow::crc16Modbus(const QByteArray &data) {
    quint16 crc = 0xFFFF;
    for (const char c : data) {
        crc ^= static_cast<quint8>(c);
        for (int i = 0; i < 8; ++i)
            crc = (crc & 1) ? static_cast<quint16>((crc >> 1) ^ 0xA001) : static_cast<quint16>(crc >> 1);
    }
    return crc;
}

QByteArray MainWindow::makeFrame(quint8 cmd, const QByteArray &data) const {
    QByteArray frame;
    frame.append(char(kHead));
    frame.append(char(kDeviceId));
    frame.append(char(kDeviceType));
    frame.append(char(cmd));
    frame.append(char(kChannel));
    frame.append(char((data.size() >> 8) & 0xFF));
    frame.append(char(data.size() & 0xFF));
    frame.append(data);
    const quint16 crc = crc16Modbus(frame);
    frame.append(char((crc >> 8) & 0xFF)); // Protocol sends CRC high byte first.
    frame.append(char(crc & 0xFF));
    return frame;
}

void MainWindow::readOne() {
    quint16 address = 0;
    if (parseHex16(readAddress_, &address, "读取地址", false)) {
        readValueDisplay_->clear();
        start(Operation::ReadOne, {{address, 0, false}});
    }
}

void MainWindow::writeOne() {
    quint16 address = 0; quint32 value = 0;
    if (parseHex16(writeAddress_, &address, "写入地址", false) && parseHex32(writeValue_, &value, "写入值"))
        start(Operation::WriteOne, {{address, value, true}});
}

void MainWindow::readRange() {
    QVector<quint16> addresses;
    if (!makeRange(rangeStart_, rangeEnd_, &addresses)) return;
    QVector<Request> requests; requests.reserve(addresses.size());
    for (quint16 address : addresses) requests.append({address, 0, false});
    start(Operation::ReadRange, requests);
}

void MainWindow::writeRange() {
    QVector<quint16> addresses; quint32 value = 0;
    if (!makeRange(rangeStart_, rangeEnd_, &addresses) || !parseHex32(rangeValue_, &value, "批量写入值")) return;
    QVector<Request> requests; requests.reserve(addresses.size());
    for (quint16 address : addresses) requests.append({address, value, true});
    start(Operation::WriteRange, requests);
}

void MainWindow::readAll() {
    QVector<quint16> addresses;
    if (!makeAllRange(&addresses)) return;
    QVector<Request> requests; requests.reserve(addresses.size());
    for (quint16 address : addresses) requests.append({address, 0, false});
    start(Operation::ReadRange, requests);
}

void MainWindow::writeAll() {
    quint32 value = 0;
    if (!parseHex32(allWriteValue_, &value, "全部写入值")) return;
    QVector<quint16> addresses;
    if (!makeAllRange(&addresses)) return;
    QVector<Request> requests; requests.reserve(addresses.size());
    for (quint16 address : addresses) requests.append({address, value, true});
    start(Operation::WriteRange, requests);
}

void MainWindow::start(Operation operation, const QVector<Request> &requests) {
    if (!serial_.isOpen()) { QMessageBox::warning(this, "未连接", "请先打开串口。"); return; }
    if (operation_ != Operation::None) { QMessageBox::warning(this, "正在运行", "请等待当前操作结束。"); return; }
    resultTable_->setRowCount(0);
    queue_ = requests; queueIndex_ = 0; failedCount_ = 0; operation_ = operation; rxBuffer_.clear();
    setBusy(true);
    appendLog(QString("开始任务，共 %1 项").arg(queue_.size()));
    sendNext();
}

void MainWindow::sendNext() {
    if (queueIndex_ >= queue_.size()) { finish(QString("任务完成：%1 项，失败 %2 项").arg(queue_.size()).arg(failedCount_), failedCount_ > 0); return; }
    const Request &request = queue_.at(queueIndex_);
    QByteArray data;
    data.append(char((request.address >> 8) & 0xFF));
    data.append(char(request.address & 0xFF));
    data.append(char(0x04));
    const quint8 cmd = request.write ? kWriteCmd : kReadCmd;
    if (request.write) { // Values use the display order: high byte first, low byte last.
        data.append(char((request.value >> 24) & 0xFF));
        data.append(char((request.value >> 16) & 0xFF));
        data.append(char((request.value >> 8) & 0xFF));
        data.append(char(request.value & 0xFF));
    }
    const QByteArray frame = makeFrame(cmd, data);
    appendLog(QString("TX [%1/%2] %3").arg(queueIndex_ + 1).arg(queue_.size()).arg(QString(frame.toHex(' ').toUpper())));
    if (serial_.write(frame) != frame.size()) {
        ++failedCount_; addResult(request.address, request.value, 0, "发送失败"); ++queueIndex_; sendNext(); return;
    }
    timeout_.start(kTimeoutMs);
}

void MainWindow::onReadyRead() {
    rxBuffer_.append(serial_.readAll());
    while (rxBuffer_.size() >= 9) {
        const int start = rxBuffer_.indexOf(char(kHead));
        if (start < 0) { rxBuffer_.clear(); return; }
        if (start > 0) rxBuffer_.remove(0, start);
        if (rxBuffer_.size() < 7) return;
        const int length = (static_cast<quint8>(rxBuffer_.at(5)) << 8) | static_cast<quint8>(rxBuffer_.at(6));
        const int total = 9 + length;
        if (rxBuffer_.size() < total) return;
        const QByteArray frame = rxBuffer_.left(total);
        rxBuffer_.remove(0, total);
        timeout_.stop();
        appendLog("RX " + QString(frame.toHex(' ').toUpper()));
        if (!consumeFrame(frame)) { ++failedCount_; ++queueIndex_; sendNext(); }
    }
}

bool MainWindow::consumeFrame(const QByteArray &frame) {
    const Request &request = queue_.at(queueIndex_);
    if (frame.size() < 9 || static_cast<quint8>(frame[1]) != kDeviceId || static_cast<quint8>(frame[2]) != kDeviceType) {
        addResult(request.address, request.value, 0, "响应头错误"); return false;
    }
    const quint16 receivedCrc = (static_cast<quint8>(frame.at(frame.size() - 2)) << 8) | static_cast<quint8>(frame.back());
    if (crc16Modbus(frame.left(frame.size() - 2)) != receivedCrc) { addResult(request.address, request.value, 0, "CRC 错误"); return false; }
    const quint8 cmd = static_cast<quint8>(frame[3]);
    const int length = (static_cast<quint8>(frame[5]) << 8) | static_cast<quint8>(frame[6]);
    const QByteArray data = frame.mid(7, length);
    if (cmd != (request.write ? kWriteCmd : kReadCmd)) { addResult(request.address, request.value, 0, "命令码不匹配"); return false; }
    if (request.write) {
        if (data.size() != 1 || static_cast<quint8>(data[0]) != 0x00) { addResult(request.address, request.value, 0, "写入失败"); return false; }
        // Write ACK succeeded; immediately read back the same address before next item.
        queue_[queueIndex_].write = false;
        appendLog("写入 ACK 成功，开始回读校验");
        sendNext();
        return true;
    }
    if (data.size() != 7 || static_cast<quint8>(data[2]) != 0x04) { addResult(request.address, 0, 0, "读取响应长度错误"); return false; }
    // READ_REG responses return the address as addr_L, addr_H (little-endian).
    const quint16 returnedAddress = static_cast<quint8>(data[0]) |
                                    (static_cast<quint16>(static_cast<quint8>(data[1])) << 8);
    const quint32 value = (static_cast<quint32>(static_cast<quint8>(data[3])) << 24) |
                          (static_cast<quint32>(static_cast<quint8>(data[4])) << 16) |
                          (static_cast<quint32>(static_cast<quint8>(data[5])) << 8) |
                          static_cast<quint8>(data[6]);
    if (returnedAddress != request.address) { addResult(request.address, request.value, value, "返回地址不匹配"); return false; }
    const bool verify = operation_ == Operation::WriteOne || operation_ == Operation::WriteRange;
    const bool ok = !verify || value == request.value;
    if (operation_ == Operation::ReadOne && ok)
        readValueDisplay_->setText(hex(value, 8));
    addResult(request.address, verify ? request.value : 0, value, ok ? (verify ? "写入校验成功" : "读取成功") : "写入校验失败");
    if (!ok) ++failedCount_;
    ++queueIndex_; sendNext();
    return true;
}

void MainWindow::onTimeout() {
    if (operation_ == Operation::None || queueIndex_ >= queue_.size()) return;
    const Request &request = queue_.at(queueIndex_);
    appendLog("等待响应超时");
    ++failedCount_; addResult(request.address, request.value, 0, "超时"); ++queueIndex_; sendNext();
}

void MainWindow::addResult(quint16 address, quint32 expected, quint32 actual, const QString &state) {
    const int row = resultTable_->rowCount(); resultTable_->insertRow(row);
    const bool isWriteVerification = operation_ == Operation::WriteOne || operation_ == Operation::WriteRange;
    const QStringList texts = {hex(address, 4), isWriteVerification ? hex(expected, 8) : "-", hex(actual, 8), state};
    for (int col = 0; col < texts.size(); ++col) resultTable_->setItem(row, col, new QTableWidgetItem(texts.at(col)));
}

void MainWindow::finish(const QString &message, bool failed) {
    timeout_.stop(); operation_ = Operation::None; setBusy(false);
    status_->setText(failed ? "任务完成（有失败）" : "任务完成"); appendLog(message);
}

void MainWindow::setBusy(bool busy) {
    readButton_->setEnabled(!busy); writeButton_->setEnabled(!busy);
    rangeReadButton_->setEnabled(!busy); rangeWriteButton_->setEnabled(!busy);
    readAllButton_->setEnabled(!busy); writeAllButton_->setEnabled(!busy);
}

void MainWindow::exportResults() {
    const QString fileName = QFileDialog::getSaveFileName(this, "导出结果", "hist_results.txt", "Text files (*.txt)");
    if (fileName.isEmpty()) return;
    QFile file(fileName);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) { QMessageBox::critical(this, "导出失败", file.errorString()); return; }
    QTextStream out(&file);
    out << "Address\tExpected\tActual\tResult\n";
    for (int row = 0; row < resultTable_->rowCount(); ++row) {
        for (int col = 0; col < resultTable_->columnCount(); ++col) {
            if (col) out << '\t';
            out << resultTable_->item(row, col)->text();
        }
        out << '\n';
    }
    appendLog("结果已导出：" + fileName);
}
