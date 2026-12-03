#!/usr/bin/env python3
"""Desktop BLE temperature monitor for the PuppyToy AHT application."""

from __future__ import annotations

import asyncio
import struct
import sys
import time
from typing import Any

from bleak import BleakClient, BleakScanner
from PySide6 import QtCore, QtWidgets
import pyqtgraph as pg
from pyqtgraph.graphicsItems.DateAxisItem import DateAxisItem


SERVICE_UUID = "7b3e0001-6a7b-4a1f-9e1b-5c9a21d01000"
RX_UUID = "7b3e0002-6a7b-4a1f-9e1b-5c9a21d01000"
TX_UUID = "7b3e0003-6a7b-4a1f-9e1b-5c9a21d01000"
DEVICE_NAME = "PoodleToy-AHT"

MSG_TEMPERATURE = 0x01
MSG_SET_PERIOD = 0x10
MSG_PERIOD_CONFIRMED = 0x11
MSG_GET_PERIOD = 0x12
MSG_ERROR = 0x7F
PERIODS = (5, 30, 60, 300, 600)


class BleWorker(QtCore.QThread):
    devices_found = QtCore.Signal(object)
    connection_changed = QtCore.Signal(bool, str)
    packet_received = QtCore.Signal(bytes)
    error = QtCore.Signal(str)
    ready = QtCore.Signal()

    def __init__(self) -> None:
        super().__init__()
        self.loop: asyncio.AbstractEventLoop | None = None
        self.client: BleakClient | None = None

    def run(self) -> None:
        self.loop = asyncio.new_event_loop()
        asyncio.set_event_loop(self.loop)
        self.ready.emit()
        try:
            self.loop.run_forever()
        finally:
            pending = asyncio.all_tasks(self.loop)
            for task in pending:
                task.cancel()
            if pending:
                self.loop.run_until_complete(
                    asyncio.gather(*pending, return_exceptions=True)
                )
            self.loop.close()

    def submit(self, coroutine: Any) -> None:
        if self.loop is None or not self.isRunning():
            coroutine.close()
            self.error.emit("BLE worker ainda não está pronto")
            return
        future = asyncio.run_coroutine_threadsafe(coroutine, self.loop)

        def report_exception(done: Any) -> None:
            try:
                done.result()
            except Exception as exc:  # surfaced to the GUI instead of lost in thread
                self.error.emit(str(exc))

        future.add_done_callback(report_exception)

    async def scan(self) -> None:
        devices = await BleakScanner.discover(timeout=6.0)
        rows = []
        for device in devices:
            name = device.name or "(sem nome)"
            rows.append((name, device.address))
        self.devices_found.emit(rows)

    async def connect_device(self, address: str) -> None:
        if self.client is not None and self.client.is_connected:
            await self.client.disconnect()

        def on_disconnect(_client: BleakClient) -> None:
            self.client = None
            self.connection_changed.emit(False, "Desconectado")

        client = BleakClient(address, disconnected_callback=on_disconnect)
        await client.connect()
        if not any(service.uuid.lower() == SERVICE_UUID for service in client.services):
            await client.disconnect()
            raise RuntimeError("O dispositivo não oferece o serviço GATT do ATB1113")
        self.client = client
        await client.start_notify(TX_UUID, self._on_notification)
        self.connection_changed.emit(True, f"Conectado: {address}")
        # The peripheral only sends its current period on request. Notifications
        # are enabled first so the confirmation can arrive immediately.
        await client.write_gatt_char(RX_UUID, bytes((MSG_GET_PERIOD,)), response=True)

    def _on_notification(self, _sender: Any, data: bytearray) -> None:
        self.packet_received.emit(bytes(data))

    async def disconnect_device(self) -> None:
        if self.client is not None and self.client.is_connected:
            await self.client.disconnect()
        self.client = None
        self.connection_changed.emit(False, "Desconectado")

    async def set_period(self, period_seconds: int) -> None:
        if self.client is None or not self.client.is_connected:
            raise RuntimeError("Conecte-se à PoodleToy antes de configurar o período")
        if period_seconds not in PERIODS:
            raise ValueError("Período inválido")
        packet = bytes((MSG_SET_PERIOD,)) + struct.pack("<H", period_seconds)
        await self.client.write_gatt_char(RX_UUID, packet, response=True)

    async def stop(self) -> None:
        if self.client is not None and self.client.is_connected:
            await self.client.disconnect()
        self.client = None
        if self.loop is not None:
            self.loop.call_soon(self.loop.stop)


class TemperatureWindow(QtWidgets.QMainWindow):
    def __init__(self) -> None:
        super().__init__()
        self.setWindowTitle("PoodleToy — Monitor de temperatura")
        self.resize(1000, 680)
        self.timestamps: list[float] = []
        self.temperatures: list[float] = []

        self.worker = BleWorker()
        self.worker.devices_found.connect(self._devices_found)
        self.worker.connection_changed.connect(self._connection_changed)
        self.worker.packet_received.connect(self._packet_received)
        self.worker.error.connect(self._show_error)
        self.worker.start()

        root = QtWidgets.QWidget()
        self.setCentralWidget(root)
        layout = QtWidgets.QVBoxLayout(root)

        device_row = QtWidgets.QHBoxLayout()
        self.device_combo = QtWidgets.QComboBox()
        self.scan_button = QtWidgets.QPushButton("Buscar BLE")
        self.connect_button = QtWidgets.QPushButton("Conectar")
        self.disconnect_button = QtWidgets.QPushButton("Desconectar")
        self.disconnect_button.setEnabled(False)
        device_row.addWidget(QtWidgets.QLabel("Dispositivo:"))
        device_row.addWidget(self.device_combo, 1)
        device_row.addWidget(self.scan_button)
        device_row.addWidget(self.connect_button)
        device_row.addWidget(self.disconnect_button)
        layout.addLayout(device_row)

        self.state_label = QtWidgets.QLabel("Desconectado")
        layout.addWidget(self.state_label)

        data_row = QtWidgets.QHBoxLayout()
        self.latest_label = QtWidgets.QLabel("Temperatura atual: —")
        self.confirmed_period_label = QtWidgets.QLabel("Período confirmado: —")
        data_row.addWidget(self.latest_label)
        data_row.addStretch(1)
        data_row.addWidget(self.confirmed_period_label)
        layout.addLayout(data_row)

        period_row = QtWidgets.QHBoxLayout()
        self.period_combo = QtWidgets.QComboBox()
        for seconds in PERIODS:
            self.period_combo.addItem(f"{seconds} s", seconds)
        self.period_button = QtWidgets.QPushButton("Aplicar período")
        self.period_button.setEnabled(False)
        period_row.addWidget(QtWidgets.QLabel("Amostragem:"))
        period_row.addWidget(self.period_combo)
        period_row.addWidget(self.period_button)
        period_row.addStretch(1)
        layout.addLayout(period_row)

        axis_row = QtWidgets.QHBoxLayout()
        self.y_min = QtWidgets.QDoubleSpinBox()
        self.y_max = QtWidgets.QDoubleSpinBox()
        for control in (self.y_min, self.y_max):
            control.setRange(-100.0, 200.0)
            control.setDecimals(1)
            control.setSingleStep(1.0)
            control.setSuffix(" °C")
        self.y_min.setValue(15.0)
        self.y_max.setValue(30.0)
        self.restore_axis_button = QtWidgets.QPushButton("Restaurar 15–30 °C")
        self.clear_button = QtWidgets.QPushButton("Limpar histórico")
        axis_row.addWidget(QtWidgets.QLabel("Eixo Y de:"))
        axis_row.addWidget(self.y_min)
        axis_row.addWidget(QtWidgets.QLabel("até:"))
        axis_row.addWidget(self.y_max)
        axis_row.addWidget(self.restore_axis_button)
        axis_row.addStretch(1)
        axis_row.addWidget(self.clear_button)
        layout.addLayout(axis_row)

        self.plot = pg.PlotWidget(axisItems={"bottom": DateAxisItem(orientation="bottom")})
        self.plot.setLabel("left", "Temperatura", units="°C")
        self.plot.setLabel("bottom", "Horário de recebimento")
        self.plot.showGrid(x=True, y=True, alpha=0.25)
        self.curve = self.plot.plot([], [], pen=pg.mkPen("#1976d2", width=2),
                                    symbol="o", symbolSize=6)
        layout.addWidget(self.plot, 1)

        self.scan_button.clicked.connect(lambda: self.worker.submit(self.worker.scan()))
        self.connect_button.clicked.connect(self._connect_selected)
        self.disconnect_button.clicked.connect(
            lambda: self.worker.submit(self.worker.disconnect_device())
        )
        self.period_button.clicked.connect(self._apply_period)
        self.restore_axis_button.clicked.connect(self._restore_axis)
        self.clear_button.clicked.connect(self._clear_history)
        self.y_min.valueChanged.connect(self._update_axis)
        self.y_max.valueChanged.connect(self._update_axis)

    @QtCore.Slot()
    def _connect_selected(self) -> None:
        address = self.device_combo.currentData()
        if address:
            self.connect_button.setEnabled(False)
            self.state_label.setText(f"Conectando a {address}…")
            self.worker.submit(self.worker.connect_device(address))

    @QtCore.Slot()
    def _apply_period(self) -> None:
        period = int(self.period_combo.currentData())
        self.worker.submit(self.worker.set_period(period))
        self.state_label.setText(f"Enviado pedido de período: {period} s; aguardando confirmação…")

    @QtCore.Slot(object)
    def _devices_found(self, rows: list[tuple[str, str]]) -> None:
        self.device_combo.clear()
        for name, address in rows:
            label = f"{name} — {address}"
            self.device_combo.addItem(label, address)
        matching = [i for i, (name, _address) in enumerate(rows) if name == DEVICE_NAME]
        if matching:
            self.device_combo.setCurrentIndex(matching[0])

    @QtCore.Slot(bool, str)
    def _connection_changed(self, connected: bool, message: str) -> None:
        self.state_label.setText(message)
        self.connect_button.setEnabled(not connected)
        self.disconnect_button.setEnabled(connected)
        self.period_button.setEnabled(connected)

    @QtCore.Slot(bytes)
    def _packet_received(self, packet: bytes) -> None:
        if not packet:
            return
        kind = packet[0]
        if kind == MSG_TEMPERATURE:
            if len(packet) != 3:
                self._show_error("Mensagem de temperatura com tamanho inválido")
                return
            centi_c = struct.unpack_from("<h", packet, 1)[0]
            temperature = centi_c / 100.0
            received = time.time()
            self.timestamps.append(received)
            self.temperatures.append(temperature)
            self.latest_label.setText(f"Temperatura atual: {temperature:.2f} °C")
            self._refresh_plot()
        elif kind == MSG_PERIOD_CONFIRMED:
            if len(packet) != 3:
                self._show_error("Confirmação de período com tamanho inválido")
                return
            seconds = struct.unpack_from("<H", packet, 1)[0]
            self.confirmed_period_label.setText(f"Período confirmado: {seconds} s")
            index = self.period_combo.findData(seconds)
            if index >= 0:
                self.period_combo.setCurrentIndex(index)
            self.state_label.setText(f"Período de amostragem confirmado: {seconds} s")
        elif kind == MSG_ERROR:
            if len(packet) != 3:
                self._show_error("Mensagem de erro com tamanho inválido")
                return
            self._show_error(f"PoodleToy informou erro {packet[2]} na operação 0x{packet[1]:02x}")
        else:
            self._show_error(f"Tipo de mensagem BLE desconhecido: 0x{kind:02x}")

    @QtCore.Slot(str)
    def _show_error(self, message: str) -> None:
        self.state_label.setText(f"Erro: {message}")
        self.connect_button.setEnabled(not self.disconnect_button.isEnabled())

    def _refresh_plot(self) -> None:
        self.curve.setData(self.timestamps, self.temperatures)
        if self.timestamps:
            start = self.timestamps[0]
            end = max(self.timestamps[-1], start + 1.0)
            self.plot.setXRange(start, end + max(1.0, (end - start) * 0.02), padding=0)
        self._update_axis()

    @QtCore.Slot()
    def _update_axis(self) -> None:
        low = self.y_min.value()
        high = self.y_max.value()
        if low < high:
            self.plot.setYRange(low, high, padding=0)

    @QtCore.Slot()
    def _restore_axis(self) -> None:
        self.y_min.setValue(15.0)
        self.y_max.setValue(30.0)

    @QtCore.Slot()
    def _clear_history(self) -> None:
        self.timestamps.clear()
        self.temperatures.clear()
        self.latest_label.setText("Temperatura atual: —")
        self.curve.setData([], [])

    def closeEvent(self, event: QtCore.QEvent) -> None:  # noqa: N802 (Qt API name)
        if self.worker.isRunning():
            self.worker.submit(self.worker.stop())
            self.worker.wait(5000)
        event.accept()


def main() -> int:
    app = QtWidgets.QApplication(sys.argv)
    pg.setConfigOptions(antialias=True)
    window = TemperatureWindow()
    window.show()
    return app.exec()


if __name__ == "__main__":
    raise SystemExit(main())
