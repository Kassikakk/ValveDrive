import sys
import csv

import serial

from PyQt5.QtCore import QTimer
from PyQt5.QtWidgets import (
    QApplication,
    QWidget,
    QPushButton,
    QLabel,
    QLineEdit,
    QDoubleSpinBox,
    QFileDialog,
    QGridLayout,
    QVBoxLayout,
    QHBoxLayout,
    QMessageBox,
    QGroupBox,
)

import pyqtgraph as pg


class PressureLogger(QWidget):

    def __init__(self):
        super().__init__()

        self.serial_port = None

        self.times_us = []
        self.pressures = []

        self.receiving_data = False
        self.measurement_running = False

        self.rx_buffer = b""

        # -----------------------------------------------------
        # Serial polling
        # -----------------------------------------------------

        self.serial_timer = QTimer(self)
        self.serial_timer.setInterval(10)
        self.serial_timer.timeout.connect(self.poll_serial)

        # -----------------------------------------------------
        # Acquisition timeout
        # -----------------------------------------------------

        self.acquisition_timeout = QTimer(self)
        self.acquisition_timeout.setSingleShot(True)
        self.acquisition_timeout.timeout.connect(
            self.measurement_timeout
        )

        self.create_ui()

    # =========================================================
    # UI
    # =========================================================

    def create_ui(self):

        self.setWindowTitle("SDP810 Pressure Logger")
        self.resize(900, 600)

        # -----------------------------------------------------
        # Connection controls
        # -----------------------------------------------------

        self.port_edit = QLineEdit("COM10")

        self.connect_button = QPushButton("Connect")
        self.connect_button.clicked.connect(
            self.toggle_connection
        )

        connection_layout = QHBoxLayout()
        connection_layout.addWidget(QLabel("Port:"))
        connection_layout.addWidget(self.port_edit)
        connection_layout.addWidget(self.connect_button)

        connection_group = QGroupBox("Serial connection")
        connection_group.setLayout(connection_layout)

        # -----------------------------------------------------
        # Acquisition controls
        # -----------------------------------------------------

        self.total_time_spin = QDoubleSpinBox()
        self.total_time_spin.setRange(0.01, 10.0)
        self.total_time_spin.setDecimals(3)
        self.total_time_spin.setSingleStep(0.1)
        self.total_time_spin.setValue(1.0)
        self.total_time_spin.setSuffix(" s")

        self.fall_time_spin = QDoubleSpinBox()
        self.fall_time_spin.setRange(0.0, 10.0)
        self.fall_time_spin.setDecimals(3)
        self.fall_time_spin.setSingleStep(0.1)
        self.fall_time_spin.setValue(0.5)
        self.fall_time_spin.setSuffix(" s")

        self.start_button = QPushButton("Start")
        self.start_button.setEnabled(False)
        self.start_button.clicked.connect(
            self.start_measurement
        )

        self.save_button = QPushButton("Save CSV")
        self.save_button.setEnabled(False)
        self.save_button.clicked.connect(
            self.save_csv
        )

        acquisition_layout = QGridLayout()

        acquisition_layout.addWidget(
            QLabel("Acquisition time:"), 0, 0
        )
        acquisition_layout.addWidget(
            self.total_time_spin, 0, 1
        )

        acquisition_layout.addWidget(
            QLabel("Pin lowering time:"), 1, 0
        )
        acquisition_layout.addWidget(
            self.fall_time_spin, 1, 1
        )

        acquisition_layout.addWidget(
            self.start_button, 0, 2
        )

        acquisition_layout.addWidget(
            self.save_button, 1, 2
        )

        acquisition_group = QGroupBox("Acquisition")
        acquisition_group.setLayout(acquisition_layout)

        # -----------------------------------------------------
        # Status
        # -----------------------------------------------------

        self.status_label = QLabel("Disconnected")

        # -----------------------------------------------------
        # Plot
        # -----------------------------------------------------

        self.plot = pg.PlotWidget()

        self.plot.setLabel(
            "bottom",
            "Time",
            units="s"
        )

        self.plot.setLabel(
            "left",
            "Differential pressure",
            units="Pa"
        )

        self.plot.showGrid(
            x=True,
            y=True,
            alpha=0.3
        )

        self.curve = self.plot.plot(
            [],
            [],
            pen=pg.mkPen(width=2)
        )

        # A vertical marker for GPIO falling edge
        self.fall_line = pg.InfiniteLine(
            angle=90,
            movable=False
        )

        self.plot.addItem(self.fall_line)

        # -----------------------------------------------------
        # Main layout
        # -----------------------------------------------------

        layout = QVBoxLayout()

        layout.addWidget(connection_group)
        layout.addWidget(acquisition_group)
        layout.addWidget(self.status_label)
        layout.addWidget(self.plot, stretch=1)

        self.setLayout(layout)

    # =========================================================
    # Serial connection
    # =========================================================

    def toggle_connection(self):

        if self.serial_port is None:
            self.connect_serial()
        else:
            self.disconnect_serial()

    def connect_serial(self):

        port_name = self.port_edit.text().strip()

        if not port_name:
            QMessageBox.warning(
                self,
                "Serial port",
                "Please enter a serial port name."
            )
            return

        try:
            self.serial_port = serial.Serial(
                port=port_name,
                baudrate=115200,
                timeout=0
            )

        except serial.SerialException as exc:

            QMessageBox.critical(
                self,
                "Connection error",
                str(exc)
            )

            self.serial_port = None
            return

        self.rx_buffer = b""

        self.serial_timer.start()

        self.connect_button.setText("Disconnect")
        self.port_edit.setEnabled(False)

        self.start_button.setEnabled(True)

        self.status_label.setText(
            f"Connected to {port_name}"
        )

    def disconnect_serial(self):

        self.serial_timer.stop()
        self.acquisition_timeout.stop()

        if self.serial_port is not None:

            try:
                self.serial_port.close()
            except Exception:
                pass

        self.serial_port = None

        self.connect_button.setText("Connect")
        self.port_edit.setEnabled(True)

        self.start_button.setEnabled(False)

        self.measurement_running = False
        self.receiving_data = False

        self.status_label.setText("Disconnected")

    # =========================================================
    # Start measurement
    # =========================================================

    def start_measurement(self):

        if self.serial_port is None:
            return

        total_s = self.total_time_spin.value()
        fall_s = self.fall_time_spin.value()

        if fall_s > total_s:

            QMessageBox.warning(
                self,
                "Invalid timing",
                "Pin lowering time must not exceed "
                "the full acquisition time."
            )

            return

        total_us = round(total_s * 1_000_000)
        fall_us = round(fall_s * 1_000_000)

        # Clear previous incoming measurement state.
        self.times_us = []
        self.pressures = []

        self.receiving_data = False
        self.measurement_running = True

        self.save_button.setEnabled(False)
        self.start_button.setEnabled(False)

        self.curve.setData([], [])

        self.fall_line.setPos(fall_s)

        command = (
            f"START {total_us} {fall_us}\n"
        )

        try:
            self.serial_port.write(
                command.encode("ascii")
            )

        except serial.SerialException as exc:

            self.status_label.setText(
                f"Serial error: {exc}"
            )

            self.measurement_finished()
            return

        self.status_label.setText(
            "Measurement running..."
        )

        # Give acquisition several seconds of margin for
        # transfer and processing.
        timeout_ms = int(
            total_s * 1000 + 5000
        )

        self.acquisition_timeout.start(
            timeout_ms
        )

    # =========================================================
    # Serial polling
    # =========================================================

    def poll_serial(self):

        if self.serial_port is None:
            return

        try:
            count = self.serial_port.in_waiting

            if count:
                data = self.serial_port.read(count)
                self.rx_buffer += data

        except serial.SerialException as exc:

            self.status_label.setText(
                f"Serial error: {exc}"
            )

            self.disconnect_serial()
            return

        # Process complete lines only.
        while b"\n" in self.rx_buffer:

            line, self.rx_buffer = (
                self.rx_buffer.split(b"\n", 1)
            )

            line = line.decode(
                "ascii",
                errors="replace"
            ).strip()

            self.process_line(line)

    # =========================================================
    # Process protocol
    # =========================================================

    def process_line(self, line):

        if not line:
            return

        if line == "READY":

            self.status_label.setText(
                "ESP32 ready"
            )

            return

        if line == "ACK":

            self.status_label.setText(
                "Acquiring..."
            )

            return

        if line == "BEGIN":

            self.receiving_data = True

            self.times_us = []
            self.pressures = []

            self.status_label.setText(
                "Receiving data..."
            )

            return

        if line == "END":

            self.receiving_data = False

            self.acquisition_timeout.stop()

            self.update_plot()

            self.measurement_finished()

            self.status_label.setText(
                f"Measurement complete: "
                f"{len(self.times_us)} samples"
            )

            return

        if line.startswith("ERROR"):

            self.acquisition_timeout.stop()

            self.receiving_data = False

            self.measurement_finished()

            self.status_label.setText(line)

            QMessageBox.warning(
                self,
                "ESP32 error",
                line
            )

            return

        # -----------------------------------------------------
        # Measurement data
        # -----------------------------------------------------

        if self.receiving_data:

            fields = line.split()

            if len(fields) != 2:
                return

            try:
                t_us = int(fields[0])
                pressure = float(fields[1])

            except ValueError:
                return

            self.times_us.append(t_us)
            self.pressures.append(pressure)

    # =========================================================
    # Measurement completed
    # =========================================================

    def measurement_finished(self):

        self.measurement_running = False

        if self.serial_port is not None:
            self.start_button.setEnabled(True)

        self.save_button.setEnabled(
            len(self.times_us) > 0
        )

    # =========================================================
    # Timeout
    # =========================================================

    def measurement_timeout(self):

        self.measurement_running = False
        self.receiving_data = False

        if self.serial_port is not None:
            self.start_button.setEnabled(True)

        self.status_label.setText(
            "Measurement timed out"
        )

        QMessageBox.warning(
            self,
            "Timeout",
            "No complete measurement was received "
            "within the expected time."
        )

    # =========================================================
    # Plot
    # =========================================================

    def update_plot(self):

        if not self.times_us:
            return

        times_s = [
            t / 1_000_000.0
            for t in self.times_us
        ]

        self.curve.setData(
            times_s,
            self.pressures
        )

        self.plot.enableAutoRange()

    # =========================================================
    # Save tab-delimited CSV
    # =========================================================

    def save_csv(self):

        if not self.times_us:
            return

        filename, _ = QFileDialog.getSaveFileName(
            self,
            "Save measurement",
            "pressure.csv",
            "CSV files (*.csv);;All files (*)"
        )

        if not filename:
            return

        try:

            with open(
                filename,
                "w",
                newline="",
                encoding="utf-8"
            ) as f:

                writer = csv.writer(
                    f,
                    delimiter="\t"
                )

				#Uncomment if header row needed
				#writer.writerow([
                #    "time_us",
                #    "pressure_Pa"
                #])

                for t, p in zip(
                    self.times_us,
                    self.pressures
                ):
                    writer.writerow([
                        t,
                        f"{p:.6f}"
                    ])

        except OSError as exc:

            QMessageBox.critical(
                self,
                "Save error",
                str(exc)
            )

            return

        self.status_label.setText(
            f"Saved {len(self.times_us)} samples "
            f"to {filename}"
        )

    # =========================================================
    # Window close
    # =========================================================

    def closeEvent(self, event):

        if self.serial_port is not None:

            try:
                self.serial_port.close()
            except Exception:
                pass

        event.accept()


if __name__ == "__main__":

    app = QApplication(sys.argv)

    window = PressureLogger()
    window.show()

    sys.exit(app.exec_())