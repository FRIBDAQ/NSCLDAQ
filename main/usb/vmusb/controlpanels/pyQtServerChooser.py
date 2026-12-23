#    This software is Copyright by the Board of Trustees of Michigan
#    State University (c) Copyright 2014, 2026
#
#    You may use this software under the terms of the GNU public license
#    (GPL).  The terms of this license are described at:
#
#     http://www.gnu.org/licenses/gpl.txt
#
#	     FRIB
#	     Michigan State University
#	     East Lansing, MI 48824-1321
'''
Provide a Qt chooser of for the slow control server
Note that a list of the servers advertised in the port
manager of the  remote system with the server prefix 
VMUSBRezadout is provided and selecting one of those
(double click) loads that port in to the port field.

Entering a host populates that list.
'''
import getpass

from nscldaq.portmanager.PortManager import PortManager
from PyQt6.QtCore import QModelIndex, QObject, pyqtSignal
from PyQt6.QtGui import QIntValidator, QStandardItem, QStandardItemModel
from PyQt6.QtWidgets import (
    QAbstractItemView,
    QHBoxLayout,
    QLabel,
    QLineEdit,
    QMessageBox,
    QTableView,
    QVBoxLayout,
    QWidget
)


class PortModel(QStandardItemModel):
    '''
    Model to hold server/port pairs for a given host.
    Invoke the update slot to refresh the contents of the model
    for a specific host.
    
    The 'rows' of this model are intende for a QTableView widget and
    will be service-name port pairs.
    
    
    '''
    def __init__(self, parent : QObject | None = None) -> None:
        super().__init__(parent)
        
    # public slots.
    
    
    def update(self, host : str) -> None:
        '''
            Load the model with the ports from the specified host.
            @param host - host in which to generate the model.
            @note Only ports advertised by the current user are listed.
        '''
        self.clear()    # for the second and subsequent calls.
        self.setHorizontalHeaderLabels(['Service', 'Port'])
        
        pm = PortManager(host)
        listing = pm.find(beginswith = 'VMUSBReadout', user=getpass.getuser())
        for item in listing:
            service = item['service']
            port    = str(item['port'])
            self.appendRow([QStandardItem(service), QStandardItem(port)])

class PortTable(QTableView):
    select = pyqtSignal(int)
    '''
    Just a table that's constructed with a specirfic model (PortModel).
    select is signalled with a port number if an item is double clicked.
    '''
    def __init__(self, model : PortModel, parent : QWidget | None) -> None:
        '''
        @param model - The model we'll use.
        @param parent - Our parent in the widget hierarchy.
        '''
        super().__init__(parent)
        self.setModel(model)
        
        self.doubleClicked.connect(self._select)
        
        # Turn off editing
        
        self.setEditTriggers(QAbstractItemView.EditTrigger.NoEditTriggers)
    
    
    # Internal slots
    
    def _select(self, index : QModelIndex) -> None:
        # double click slot index is the item that was double clicked.
        row = index.row()
        col = 1                      # the port column.
        port = int(self.model().item(row, col).text())
        self.select.emit(port)
    
class ServiceSelector(QWidget):
    ''' 
        This contains the widget for selecting a port/host. Normally
        it gets encapsulated in a dialog.
        Attributes:
        host - host the user selected.
        port - port the user selected.
        
        As far as operation goes, when the host line edit emits editing finished,
        we restock the port model from the selected host.
        
        We provide attributes for the host and port which can be fetched by the user.
        modifying the host will, of course, restock the port table.
    '''
    def __init__(self, parent : QWidget | None = None) -> None:
        super().__init__(parent)
        
        self.setLayout(QVBoxLayout())   # Layout from top to bottom
        layout = self.layout()
        
        # The service/port table.
        
        self._serviceModel = PortModel()
        self._portTable = PortTable(self._serviceModel, self)
        self._portTable.select.connect(self.setPort)
        layout.addWidget(self._portTable)

        # The vertical strip containing the host and port prompt:
        
        promptlayout  = QHBoxLayout()
        promptlayout.addWidget(QLabel('Host:', self))
        self._host = QLineEdit(self)
        self._host.editingFinished.connect(self._updateTable)
        promptlayout.addWidget(self._host)
        promptlayout.addWidget(QLabel('Port:', self))
        self._port = QLineEdit(self)
        self._port.setValidator(QIntValidator(1024, 65535, self))
        self.setPort(27000)
        promptlayout.addWidget(self._port)
                               
        layout.addLayout(promptlayout)
        
    # Attributes:
    
    def host(self) -> str:
        return self._host.text()
    def setHost(self, newhost : str) -> None:
        self._host.setText(newhost)
        self._updateTable()     # Refresh contents of the model.
        
    def port(self) -> int:
        try:
            return int(self._port.text())
        except ValueError:
            None
    def setPort(self, newPort  : int) -> None:
        self._port.setText(str(newPort))
    
    # Private Slots:
    
    def _updateTable(self) -> None:
        requestedHost = self._host.text()
        try:
            self._serviceModel.update(requestedHost)
        except Exception as e:  # noqa: BLE001
            msg = f'Unable to get port list from {requestedHost} : {e}'
            QMessageBox.warning(self, 'update failed', msg)
            
            
        
# Test code:

if __name__ == "__main__":
    import sys
    from nscldaq.mg_configutils import OkDialog
    from PyQt6.QtWidgets import QApplication, QMainWindow
    
    app = QApplication(sys.argv)
    
    widget = ServiceSelector()
    dlg    = OkDialog(widget, None)
    dlg.exec()
    
    print(widget.host(), widget.port())
    