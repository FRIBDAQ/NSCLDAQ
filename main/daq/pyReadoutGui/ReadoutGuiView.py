#!/usr/bin/env python3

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
@file ReadoutGuiView.py
@brief Presents the entire python ReadoutGUi view.
@author Ron Fox
'''

from nscldaq.readoutgui import OutputManager, RunParamsView, RunTimerView, StateView
from PyQt6.QtCore import Qt, pyqtSignal
from PyQt6.QtGui import QAction
from PyQt6.QtWidgets import (
    QApplication,
    QCheckBox,
    QHBoxLayout,
    QLabel,
    QMainWindow,
    QMenu,
    QSizePolicy,
    QVBoxLayout,
    QWidget,
    QWidgetAction,
)


class ReadoutGuiCentralWidget(QWidget):
    '''
        This class is the central widget of the ReadoutGuiView.  It contains the
        RunParameters, State and Timed, and an OutputManager run controls.  These can be fetched
        from us via the public methods:
        
        RunParameters - Gets the RunParamsView widget. See docs for nscldaq.readoutgui.RunParamsView.RunParamsview
        StateControls - Gets the StateView.  See docs for nscldaq.readoutgui.StateView.StateButtons
        RunTimer      - Gets the timed run controls. See docs for nscldaq.readoutgui.RunTimer.RunTimer
        Outputs       - Gets the OutputManager. See docs for nscldaq.reaodutgui.OutputManager.OutputManager.
        Recording     - Recording checkbox.
        
        Layout        - Retrieves the QVBoxLayout that does the layout of our widget.  This
                        allows extensions to add to the widget dynamically.
    '''
    
    def __init__(self, parent : QWidget | None = None):
        super().__init__(parent)
    
        # THe entire layout is vertical ranges:
        
        self._layout = QVBoxLayout()
        self.setLayout(self._layout)
        
        # We're going to want to control how things resize:
        
        fixedHeight = QSizePolicy(
            QSizePolicy.Policy.MinimumExpanding,     # Horizontal
            QSizePolicy.Policy.Fixed,                # Vertical
        )
        fullyStretched = QSizePolicy(
            QSizePolicy.Policy.MinimumExpanding,
            QSizePolicy.Policy.MinimumExpanding,
        )
        
        self._runparams = RunParamsView.RunParamsView(self)
        self._runparams.setSizePolicy(fixedHeight)
        self._layout.addWidget(self._runparams)
        
        # The StateView and RunTimerView are side by side:
        
        rslayout = QHBoxLayout()
        
        self._state = StateView.StateButtons(self)
        self._state.setSizePolicy(fixedHeight)
        rslayout.addWidget(self._state)
        
        self._timedruns = RunTimerView.RunTimerView(self)
        self._timedruns.setSizePolicy(fixedHeight)
        rslayout.addWidget(self._timedruns)    
        
        self._layout.addLayout(rslayout)
        
        # Recording button:
        
        self._recording = QCheckBox('Recording', self)
        self._recording.setSizePolicy(fixedHeight)
        self._layout.addWidget(self._recording)
        
        #  Below all of ths is the output manager.
        
        self._output = OutputManager.OutputManager(self)
        self._output.setSizePolicy(fullyStretched)
        self._layout.addWidget(self._output)
    
        self._disableOnEnslaved = (self._state, self._timedruns, self._runparams, self._recording)
        self._wasTimed = False  # Saved state of timed run thingy when enslaved.
    
    # Public methods just allow clients to get components of the interface:
    
    def RunParameters(self) -> RunParamsView.RunParamsView:
        '''
        @return RunParamsView.RunParamsView - The run parameters view (title and run number)
        
        '''
        return self._runparams
    
    def StateControls(self) -> StateView.StateButtons:
        '''
        @return StateView.StateView - the widget that has the state control button(s)
        '''
        return self._state

    def RunTimer(self) -> RunTimerView.RunTimerView:
        '''
        @return RunTimerView.RunTimerView - the widget that has the timed run controls and elapsed time.
        '''
        return self._timedruns
    
    def Recording(self) -> QCheckBox:
        ''' 
        @return QCheckBox - the recording control.
        '''
        return self._recording
    
    def Outputs(self) -> OutputManager.OutputManager:
        '''
        @return OutputManager.OutputManager  - The output manager widget (tabs with outputs)
        '''
        return self._output
    
    def Layout(self) -> QVBoxLayout:
        '''
        @return QVBoxLayout - The layout of the widget.
        '''
        return self.layout()
        
    def enslave(self) -> None:
        '''
        Disables the controls that should be disabled when we are enslaved.
        '''
        for widget in self._disableOnEnslaved:
            widget.setDisabled(True)
        # We have to turn off the runtimer view's timed run:
        # since the  master has full control over that stuff.
        
        self._wasTimed =  self._timedruns.timed()    # Save the state 
        self._timedruns.setTimed(False)              # to restore.
    def emancipate(self) -> None:
        '''
        Enables the controls that get disabled when we are enslaved.
        '''
        for widget in self._disableOnEnslaved:
            widget.setDisabled(False)
        
        # If we have a saved state for the timed run checkbox, set it.
        
        if self._wasTimed is not None and self._wasTimed:
            self._timedruns.setTimed(self._wasTimed)
        
class ReadoutGuiMainWindow(QMainWindow):
    ''''
        This widget will be the central widget of the Readout GUI app.
        The Central Widget will be a ReadoutGuiCentralWidget.
        The status bar will have a permanent widget  in which
        messages can be set (see below).  This is intended to be used
        for the recorded data satatus.
        
        Methods:
            (All of the QCentralWidget methods of course)
            setStatusMessage - Sets the message in the permanent status bar widget.
        
        Signals:
        File Menu:
            fileMenuLoad       - Load a python script.
            fileMenuAddLibrary - add a directory to the module search path.
            fileLog            - Start logging
            fileDisableLog     - Disable logging.
            fileExit           - Exit program.
        Data Source Menu:
            dsAddSource        - Add a data source.
            dsDeleteSource     - Delete a data source
            dsListSources      - List data sources
        Event Log menu:
            evlogAdd           - Add an  event log.
            evlogList          - List event logs.
            evlogEnable        - Enable/disable event logs.
            evlogDelete        - Delete event loggers.
        Enslavement Menu:
            slaveConfigure     - Set the configuration of the slave server.
            slaveEnable        - enable/disable slave server.
            outputServerConfigure - configure the output server.
        Event builder menu:
            evbAdd            - Define a new event builder.
            evbEdit           - Edit an existing event builder.
            evbDelete         - Remove an event builder definition 
    '''
    # Signals:
    
    fileMenuLoad       = pyqtSignal()
    fileMenuAddLibrary = pyqtSignal()
    fileLog            = pyqtSignal()
    fileDisableLog     = pyqtSignal()
    fileExit           = pyqtSignal()
    
    dsAddSource        = pyqtSignal()
    dsEditSource       = pyqtSignal()
    dsDeleteSource     = pyqtSignal()
    dsListSources      = pyqtSignal()
    
    evlogAdd           = pyqtSignal()
    evlogList          = pyqtSignal()
    evlogEnable        = pyqtSignal()
    evlogDelete        = pyqtSignal()
    
    slaveConfigure      = pyqtSignal()
    slaveEnable         = pyqtSignal(bool)
    
    evbAdd              = pyqtSignal()
    evbEdit             = pyqtSignal()
    evbDelete           = pyqtSignal()
    
    
    outputServerConfigure = pyqtSignal()
    
    
    
    def __init__(self, parent : QWidget | None = None):
        super().__init__(parent)
        
        self.setCentralWidget(ReadoutGuiCentralWidget(self))
        sb  = self.statusBar()
        self._statusText = QLabel(sb)
        sb.addPermanentWidget(self._statusText, 50)    # 1/2 the sbar?
        
        self._createMenus()
        
    # Public methods:
    
    def setStatusMessage(self, msg : str) -> None:
        '''
        @param msg : str - The message string to put in the status text
        @note to clear, just use an empty string.
        '''
        self._statusText.setText(msg)
    
    def slaveEnabled(self) -> bool:
        '''
        @return bool - True if the enable slave menu is checked.
        '''
        return self._slaveEnable.checkState() == Qt.CheckState.Checked
    
    def setSlaveEnabled(self, state : bool) -> None:
        '''
        @param state - state of the enabled button on the GUI.
        '''
        checkstate = Qt.CheckState.Checked if state else Qt.CheckState.Unchecked
        self._slaveEnable.setCheckState(checkstate)
            
        
    # Utiltity methods:
    
    def _createMenus(self) -> None:
        # Create the menus and their actions.
        menubar = self.menuBar()
        fileMenu = menubar.addMenu('File')
        self._createFileMenu(fileMenu)
        
        dataSourceMenu = menubar.addMenu('Data Source')
        self._createDataSourceMenu(dataSourceMenu)
        
        evlogMenu = menubar.addMenu('Event Loggers')
        self._createEventLogMenu(evlogMenu)
        
        slaveMenu = menubar.addMenu('Slave Server')
        self._createSlaveServerMenu(slaveMenu)
        
        evbMenu   = menubar.addMenu('Event Builders')
        self._createEvbMenu(evbMenu)
    
    
    def _createFileMenu(self, fileMenu : QMenu) -> None:
        # Create the entries for the file menu and map the action triggers
        # to our signals.
        self._fileLoadAction = QAction('Load...', fileMenu)
        self._fileLoadAction.triggered.connect(self.fileMenuLoad)
        fileMenu.addAction(self._fileLoadAction)
        
        self._fileAddLibAction = QAction('Add Library...', fileMenu)
        self._fileAddLibAction.triggered.connect(self.fileMenuAddLibrary)
        fileMenu.addAction(self._fileAddLibAction)
        
        fileMenu.addSeparator()
        
        self._fileLogAction = QAction('Log...', fileMenu)
        self._fileLogAction.triggered.connect(self.fileLog)
        fileMenu.addAction(self._fileLogAction)
        
        self._fileDisableLogAction = QAction('Disable Logging', fileMenu)
        self._fileDisableLogAction.triggered.connect(self.fileDisableLog)
        fileMenu.addAction(self._fileDisableLogAction)
        
        fileMenu.addSeparator()
        
        self._fileExitAction = QAction('Exit...', fileMenu)
        self._fileExitAction.triggered.connect(self.fileExit)
        fileMenu.addAction(self._fileExitAction)
    
    def _createDataSourceMenu(self, menu : QMenu) -> None:
        # Create the data source menu actions and map their
        # signals to our class's signals.
        
        self._dsAddAction = QAction('Add...', menu)
        self._dsAddAction.triggered.connect(self.dsAddSource)
        menu.addAction(self._dsAddAction)
        
        self._dsEditAction = QAction('Edit...', menu)
        self._dsEditAction.triggered.connect(self.dsEditSource)
        menu.addAction(self._dsEditAction)
        
        self._dsDelSourceAction = QAction('Delete...', menu)
        self._dsDelSourceAction.triggered.connect(self.dsDeleteSource)
        menu.addAction(self._dsDelSourceAction)
        
        menu.addSeparator()
        
        self._dsListAction = QAction('List', menu)
        self._dsListAction.triggered.connect(self.dsListSources)
        menu.addAction(self._dsListAction)
        
    def _createEventLogMenu(self, menu : QMenu) -> None:
        # Create the settings menu and connect its actions to our signals.
        
        self._evlogAddAction      = QAction('Add...', menu)
        self._evlogAddAction.triggered.connect(self.evlogAdd)
        menu.addAction(self._evlogAddAction)
        
        self._evDelAction         = QAction('Delete...', menu)
        self._evDelAction.triggered.connect(self.evlogDelete)
        menu.addAction(self._evDelAction)
        
        menu.addSeparator()
        
        self._evlogListAction     = QAction('List...', menu)
        self._evlogListAction.triggered.connect(self.evlogList)
        menu.addAction(self._evlogListAction)
        
        
        self._evlogEnableAction = QAction('Enable/Disable...', menu)
        self._evlogEnableAction.triggered.connect(self.evlogEnable)
        menu.addAction(self._evlogEnableAction)
        
    def _createSlaveServerMenu(self, menu : QMenu) -> None:
        # Create the slave menu... it has the actions:
        
        # Configure
        
        self._slaveConfigAction = QAction('Configure Slave server...', menu)
        self._slaveConfigAction.triggered.connect(self.slaveConfigure)
        menu.addAction(self._slaveConfigAction)
        
        # Enable/disable checkbutton.
        
        self._slaveEnable = QCheckBox('Enable enslavement', menu)
        self._slaveEnable.clicked.connect(self._slaveEnableToggled)
        self._slaveEnableAction = QWidgetAction(menu)
        self._slaveEnableAction.setDefaultWidget(self._slaveEnable)
        menu.addAction(self._slaveEnableAction)
        
        menu.addSeparator()
        
        self._outputConfigAction  = QAction('Configure Output server..', menu)
        self._outputConfigAction.triggered.connect(self.outputServerConfigure)
        menu.addAction(self._outputConfigAction)
        
        # the output server.
 
    def _createEvbMenu(self, menu : QMenu) -> None:
        
        # Add an event builder.
        
        self._evbAddAction = QAction('Add...', menu)
        self._evbAddAction.triggered.connect(self.evbAdd)
        menu.addAction(self._evbAddAction)
        
        # Edit an existing event builder:
        
        self._evbEditAction = QAction('Edit...', menu)
        self._evbEditAction.triggered.connect(self.evbEdit)
        menu.addAction(self._evbEditAction)
        
        menu.addSeparator()
        
        # Delete an event builder.
        
        self._evbDelAction = QAction ('Delete...', menu)
        self._evbDelAction.triggered.connect(self.evbDelete)
        menu.addAction(self._evbDelAction)
 
    def _slaveEnableToggled(self) -> None:
        # The slave enable button toggled...figure out its state and emit
        # the correct signal:

        self.slaveEnable.emit(self._slaveEnable.checkState() == Qt.CheckState.Checked)
        
        
def mainWindow() -> ReadoutGuiMainWindow  | None:       
    '''
    Must be called after the applicatin and window have been instantiated.
    @return ReadoutGuiMainWindow  - The main window of the application
    @retval None if called before the app or main window were instantiated.
    '''
    app = QApplication.instance()
    if app:
        try:
            widgets = app.topLevelWidgets()
            for w in widgets:
                if type(w) == ReadoutGuiMainWindow:
                    return w
            return None
        except AttributeError:    # Testing with QCoreApplication.
            return None
    else:
        return None
     
#  Test code:

if __name__ == '__main__':
    import sys

    from PyQt6.QtCore import Qt
    from PyQt6.QtWidgets import QPushButton

    app = QApplication(sys.argv)
    win = ReadoutGuiMainWindow()
    
    win.setStatusMessage('Recording to abc.evt 100Mb')
    win.centralWidget().Outputs().setRecording(True)
    win.centralWidget().Outputs().addToMain('Run started')
    win.centralWidget().StateControls().setState('Active')
    win.centralWidget().Recording().setCheckState(Qt.CheckState.Checked)
    
    # Test run-time extensibility:
    
    button = QPushButton('MyButton', win)
    win.centralWidget().Layout().addWidget(button)
    
    win.show()
    sys.exit(app.exec())
        
        
        
    