#!/usr/bin/env python3
"""Small PC oscilloscope for direct ATB1113 ADC streaming."""
import sys
import time
from pathlib import Path

TOOLS_DIR = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(TOOLS_DIR))

from PySide6 import QtCore, QtWidgets
import numpy as np
import pyqtgraph as pg
from serial.tools import list_ports

from adc_stream_test import (
    ADC_STOP, ADC_STREAM_START, ADC_STREAM_STOP, PM_SLEEP,
    Client, StreamStats, check_ok, prepare,
)
from poodle_adc_channels import ADC_CHANNEL_MAP, lradc_for_input
from scope_buffer import SampleBuffer

DEFAULT_PERIOD_US = 2000
# This tool speaks raw UART through a transparent bridge, rather than calling
# lib/atb1113, so the UI translates A0..A5 before sending the UART command.
DEFAULT_CHANNEL = 0  # PoodleToy A0 -> LRADC2
AVG4_ENCODING = 1
MAX_BUFFER_POINTS = 30000


class SerialWorker(QtCore.QObject):
    connected = QtCore.Signal(bool)
    status = QtCore.Signal(str)
    error = QtCore.Signal(str)
    samples = QtCore.Signal(object)
    metrics = QtCore.Signal(object)
    stream_state = QtCore.Signal(bool)

    def __init__(self):
        super().__init__()
        self.client = None
        self.timer = None
        self.streaming = False
        self.stream_started_at = 0.0
        self.pending_samples = []
        self.next_metrics_at = 0.0
        self.channel = DEFAULT_CHANNEL

    @QtCore.Slot(str, int)
    def connect_port(self, port, baudrate):
        if self.client:
            return
        try:
            self.client = Client(port, 3.0, baudrate=baudrate)
            self.client.ser.reset_input_buffer()
            self.timer = QtCore.QTimer(self)
            self.timer.setInterval(5)
            self.timer.timeout.connect(self.poll)
            self.timer.start()
            self.connected.emit(True)
            self.status.emit("Conectado a {} em {} baud".format(port, baudrate))
        except Exception as exc:
            self.client = None
            self.connected.emit(False)
            self.error.emit("Falha ao abrir a serial: {}".format(exc))

    @QtCore.Slot(int)
    def start_stream(self, channel):
        if not self.client or self.streaming:
            return
        if not 0 <= channel < len(ADC_CHANNEL_MAP):
            self.error.emit("Entrada PoodleToy inválida: A0..A5")
            return
        self.channel = channel
        physical_channel = lradc_for_input(channel)
        try:
            self.pending_samples = []
            prepare(self.client, physical_channel, AVG4_ENCODING)
            response = self.client.request(
                ADC_STREAM_START,
                bytes((physical_channel,)) + DEFAULT_PERIOD_US.to_bytes(2, "little")
                + bytes((AVG4_ENCODING, 1)),
            )
            check_ok(response, ADC_STREAM_START)
            if len(response) != 14:
                raise RuntimeError("resposta ADC_STREAM_START inválida")
            stream_id = int.from_bytes(response[3:7], "little")
            period = int.from_bytes(response[7:9], "little")
            actual_channel, block_size, warmup, avg, transmit = response[9:14]
            if (period != DEFAULT_PERIOD_US or actual_channel != physical_channel
                    or not block_size or warmup != 10 or avg != AVG4_ENCODING or not transmit):
                raise RuntimeError("parâmetros retornados pelo ATB divergem da solicitação")
            self.client.stream = StreamStats(stream_id, self._sample_received)
            self.streaming = True
            self.stream_started_at = time.monotonic()
            self.next_metrics_at = self.stream_started_at + 0.5
            self.stream_state.emit(True)
            self.status.emit("Streaming iniciado: A{} (LRADC{}, AVG4, período nominal 2 ms)".format(
                channel, physical_channel))
        except Exception as exc:
            self.streaming = False
            self.stream_state.emit(False)
            self.error.emit("Falha ao iniciar streaming: {}".format(exc))

    def _sample_received(self, slot, raw):
        self.pending_samples.append((slot, raw))

    @QtCore.Slot()
    def stop_stream(self):
        if not self.client or not self.streaming:
            return
        try:
            response = self.client.request(ADC_STREAM_STOP, timeout=3.0)
            check_ok(response, ADC_STREAM_STOP)
            self.streaming = False
            self.stream_state.emit(False)
            self.status.emit("Streaming parado")
        except Exception as exc:
            self.stream_state.emit(self.streaming)
            self.error.emit("Falha ao parar streaming: {}".format(exc))
        finally:
            self._flush()

    @QtCore.Slot()
    def poll(self):
        if not self.client:
            return
        try:
            self.client.poll(0.002)
            self._flush()
            if self.streaming and time.monotonic() >= self.next_metrics_at:
                stats = self.client.stream
                elapsed = max(time.monotonic() - self.stream_started_at, 1e-9)
                self.metrics.emit({
                    "rate": stats.samples / elapsed,
                    "samples": stats.samples,
                    "missing": stats.missing,
                    "lost_blocks": stats.lost_blocks,
                    "crc": self.client.decoder.crc_errors,
                    "protocol": stats.invalid_blocks + self.client.protocol_errors
                        + self.client.decoder.format_errors + self.client.decoder.escape_errors,
                })
                self.next_metrics_at = time.monotonic() + 0.5
        except Exception as exc:
            self._close_serial()
            self.error.emit("Conexão serial perdida: {}".format(exc))

    def _flush(self):
        if self.pending_samples:
            batch = self.pending_samples
            self.pending_samples = []
            self.samples.emit(batch)

    @QtCore.Slot()
    def disconnect_port(self):
        if not self.client:
            self.connected.emit(False)
            return
        if self.streaming:
            self.stop_stream()
        try:
            check_ok(self.client.request(ADC_STOP, timeout=2.0), ADC_STOP)
            check_ok(self.client.request(PM_SLEEP, timeout=2.0), PM_SLEEP)
        except Exception:
            pass
        self._close_serial()
        self.status.emit("Desconectado")

    @QtCore.Slot()
    def shutdown(self):
        self.disconnect_port()

    def _close_serial(self):
        if self.timer:
            self.timer.stop()
            self.timer.deleteLater()
            self.timer = None
        if self.client:
            self.client.close()
            self.client = None
        self.streaming = False
        self.connected.emit(False)


class OscilloscopeWindow(QtWidgets.QMainWindow):
    connect_requested = QtCore.Signal(str, int)
    disconnect_requested = QtCore.Signal()
    start_requested = QtCore.Signal(int)
    stop_requested = QtCore.Signal()

    def __init__(self):
        super().__init__()
        self.setWindowTitle("PoodleToy ADC Oscilloscope")
        self.resize(1100, 700)
        self.sample_buffer = SampleBuffer(DEFAULT_PERIOD_US, MAX_BUFFER_POINTS)
        self.connected_state = False
        self.streaming = False
        self._build_ui()

        self.thread = QtCore.QThread(self)
        self.worker = SerialWorker()
        self.worker.moveToThread(self.thread)
        self.connect_requested.connect(self.worker.connect_port)
        self.disconnect_requested.connect(self.worker.disconnect_port)
        self.start_requested.connect(self.worker.start_stream)
        self.stop_requested.connect(self.worker.stop_stream)
        self.worker.connected.connect(self._on_connected)
        self.worker.status.connect(self.statusBar().showMessage)
        self.worker.error.connect(self._on_error)
        self.worker.samples.connect(self._on_samples)
        self.worker.metrics.connect(self._on_metrics)
        self.worker.stream_state.connect(self._on_stream_state)
        self.thread.start()

        self.refresh_ports()
        self.ui_timer = QtCore.QTimer(self)
        self.ui_timer.setInterval(40)  # 25 FPS, independent of ADC block cadence
        self.ui_timer.timeout.connect(self.update_plot)
        self.ui_timer.start()

    def _build_ui(self):
        central = QtWidgets.QWidget()
        root = QtWidgets.QVBoxLayout(central)
        controls = QtWidgets.QHBoxLayout()
        self.port = QtWidgets.QComboBox()
        self.refresh_button = QtWidgets.QPushButton("Refresh ports")
        self.baud = QtWidgets.QComboBox()
        for speed in (115200, 230400, 57600, 38400, 9600):
            self.baud.addItem(str(speed), speed)
        self.baud.setCurrentIndex(0)
        self.connect_button = QtWidgets.QPushButton("Connect")
        self.start_button = QtWidgets.QPushButton("Start")
        self.start_button.setEnabled(False)
        self.window = QtWidgets.QComboBox()
        for seconds in (0.5, 1, 2, 5, 10):
            self.window.addItem("{} s".format(seconds), float(seconds))
        self.window.setCurrentIndex(2)
        self.channel = QtWidgets.QComboBox()
        for ch in range(6):
            self.channel.addItem("A{} (LRADC{})".format(ch, ADC_CHANNEL_MAP[ch]), ch)
        self.channel.setCurrentIndex(DEFAULT_CHANNEL)
        controls.addWidget(QtWidgets.QLabel("Port")); controls.addWidget(self.port, 1)
        controls.addWidget(self.refresh_button)
        controls.addWidget(QtWidgets.QLabel("Baud")); controls.addWidget(self.baud)
        controls.addWidget(self.connect_button)
        controls.addSpacing(12)
        controls.addWidget(QtWidgets.QLabel("Canal")); controls.addWidget(self.channel)
        controls.addWidget(self.start_button)
        controls.addWidget(QtWidgets.QLabel("Janela")); controls.addWidget(self.window)
        root.addLayout(controls)

        self.plot = pg.PlotWidget()
        self.plot.setBackground("#111820")
        self.plot.showGrid(x=True, y=True, alpha=0.25)
        self.plot.setLabel("bottom", "Tempo desde o início do stream", units="s")
        self.plot.setLabel("left", "Código ADC bruto", units="raw")
        self.plot.setYRange(0, 65535, padding=0)
        self.plot.setDownsampling(auto=True, mode="peak")
        self.plot.setClipToView(True)
        self.curve = self.plot.plot([], [], pen=pg.mkPen("#55d6be", width=1.4),
                                    connect="finite")
        root.addWidget(self.plot, 1)

        trace_controls = QtWidgets.QHBoxLayout()
        self.trace_mode = QtWidgets.QComboBox()
        self.trace_mode.addItem("Traçado contínuo", True)
        self.trace_mode.addItem("Mostrar lacunas", False)
        self.gap_limit = QtWidgets.QSpinBox()
        self.gap_limit.setRange(1, 1000)
        self.gap_limit.setValue(20)
        self.gap_limit.setSuffix(" ms")
        trace_controls.addWidget(QtWidgets.QLabel("Visualização"))
        trace_controls.addWidget(self.trace_mode)
        trace_controls.addSpacing(12)
        trace_controls.addWidget(QtWidgets.QLabel("Interromper linha em lacunas maiores que"))
        trace_controls.addWidget(self.gap_limit)
        trace_controls.addStretch(1)
        root.addLayout(trace_controls)

        row = QtWidgets.QHBoxLayout()
        self.rate_label = QtWidgets.QLabel("Taxa: — S/s")
        self.loss_label = QtWidgets.QLabel("Amostras: 0 | slots ausentes: 0 | blocos perdidos: 0")
        self.error_label = QtWidgets.QLabel("CRC: 0 | protocolo: 0")
        row.addWidget(self.rate_label)
        row.addWidget(self.loss_label, 1)
        row.addWidget(self.error_label)
        root.addLayout(row)
        self.setCentralWidget(central)
        self.statusBar().showMessage("Desconectado")

        self.refresh_button.clicked.connect(self.refresh_ports)
        self.connect_button.clicked.connect(self.toggle_connection)
        self.start_button.clicked.connect(self.toggle_stream)
        self.window.currentIndexChanged.connect(self.update_plot)
        self.trace_mode.currentIndexChanged.connect(self.update_plot)
        self.gap_limit.valueChanged.connect(self.update_plot)

    def refresh_ports(self):
        selected = self.port.currentText()
        self.port.clear()
        for item in list_ports.comports():
            self.port.addItem("{} — {}".format(item.device, item.description), item.device)
        if selected:
            idx = self.port.findText(selected)
            if idx >= 0:
                self.port.setCurrentIndex(idx)

    def toggle_connection(self):
        if self.connected_state:
            self.disconnect_requested.emit()
        else:
            port = self.port.currentData()
            if not port:
                self._on_error("Nenhuma porta serial selecionada")
                return
            self.connect_button.setEnabled(False)
            self.connect_requested.emit(str(port), int(self.baud.currentData()))

    def toggle_stream(self):
        if self.streaming:
            self.start_button.setEnabled(False)
            self.stop_requested.emit()
        else:
            self.sample_buffer.clear(DEFAULT_PERIOD_US)
            self.start_button.setEnabled(False)
            self.start_requested.emit(int(self.channel.currentData()))

    @QtCore.Slot(bool)
    def _on_connected(self, connected):
        self.connected_state = connected
        self.connect_button.setEnabled(True)
        self.connect_button.setText("Disconnect" if connected else "Connect")
        self.start_button.setEnabled(connected)
        if not connected:
            self.streaming = False
            self.start_button.setText("Start")

    @QtCore.Slot(str)
    def _on_error(self, message):
        self.statusBar().showMessage(message)
        self.error_label.setText(message)
        self.error_label.setStyleSheet("color: #ff7675")

    @QtCore.Slot(object)
    def _on_samples(self, batch):
        for slot, raw in batch:
            self.sample_buffer.append(slot, raw)

    @QtCore.Slot(object)
    def _on_metrics(self, data):
        self.rate_label.setText("Taxa recebida: {:.1f} S/s".format(data["rate"]))
        self.loss_label.setText("Amostras: {} | slots ausentes: {} | blocos perdidos: {}".format(
            data["samples"], data["missing"], data["lost_blocks"]))
        self.error_label.setStyleSheet("")
        self.error_label.setText("CRC: {} | protocolo: {}".format(data["crc"], data["protocol"]))

    @QtCore.Slot(bool)
    def _on_stream_state(self, active):
        self.streaming = active
        self.start_button.setEnabled(self.connected_state)
        self.start_button.setText("Stop" if active else "Start")

    def update_plot(self):
        self.sample_buffer.set_gap_policy(
            continuous=bool(self.trace_mode.currentData()),
            break_gap_us=self.gap_limit.value() * 1000,
        )
        xs, ys = self.sample_buffer.snapshot(float(self.window.currentData()))
        if xs:
            self.curve.setData(np.asarray(xs), np.asarray(ys), connect="finite")
            right = self.sample_buffer.latest_time_s
            self.plot.setXRange(max(0.0, right-float(self.window.currentData())),
                                max(float(self.window.currentData()), right), padding=0)

    def closeEvent(self, event):
        self.ui_timer.stop()
        QtCore.QMetaObject.invokeMethod(
            self.worker, "shutdown", QtCore.Qt.ConnectionType.BlockingQueuedConnection)
        self.thread.quit()
        self.thread.wait(12000)
        event.accept()


def main():
    app = QtWidgets.QApplication(sys.argv)
    pg.setConfigOptions(antialias=False, foreground="#d8e1e8")
    window = OscilloscopeWindow()
    window.show()
    return app.exec()


if __name__ == "__main__":
    raise SystemExit(main())
