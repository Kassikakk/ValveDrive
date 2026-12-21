import sys
import serial

from PyQt5.QtWidgets import (
    QApplication,
    QWidget,
    QVBoxLayout,
    QFormLayout,
    QLineEdit,
    QPushButton,
    QLabel
)


class MainWindow(QWidget):

    def __init__(self):
        super().__init__()

        self.serial = None

        self.setWindowTitle("ESP32 State Durations")

        layout = QVBoxLayout()

        form = QFormLayout()

        self.state0 = QLineEdit("100")
        self.state1 = QLineEdit("250")
        self.state2 = QLineEdit("500")
        self.state3 = QLineEdit("1000")

        form.addRow("State 0 (ms)", self.state0)
        form.addRow("State 1 (ms)", self.state1)
        form.addRow("State 2 (ms)", self.state2)
        form.addRow("State 3 (ms)", self.state3)

        layout.addLayout(form)

        self.sendButton = QPushButton("Send")
        self.sendButton.clicked.connect(self.sendValues)

        layout.addWidget(self.sendButton)

        self.status = QLabel("Disconnected")
        layout.addWidget(self.status)

        self.setLayout(layout)

        self.connectSerial()

    def connectSerial(self):
        try:
            self.serial = serial.Serial(
                #"/dev/ttyACM0",
				"COM8",
                115200,
                timeout=1
            )

            self.status.setText("Connected")

        except Exception as e:
            self.status.setText(str(e))

    def sendValues(self):

        if self.serial is None:
            return

        command = (
            f"SET "
            f"{self.state0.text()} "
            f"{self.state1.text()} "
            f"{self.state2.text()} "
            f"{self.state3.text()}\n"
        )

        self.serial.write(command.encode())


app = QApplication(sys.argv)

window = MainWindow()
window.show()

sys.exit(app.exec_())