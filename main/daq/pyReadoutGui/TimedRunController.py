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
@file TimedRunController.py
@brief Managed ending timed runs and incrementing the elapsed run time.
@author Ron fox

Provides the TimedRunController class which interfaces
with the run timer part of the GUI it has two functions:
- on start run, start the elapsed run timer.
- on end run,   stop the elapsed run timer.
- on receiving an end signal from the timer, end the run.

We must interact with the statemachine and the RunTimerView of the main gui.
Note that we can't know that's available until the first begin run...
'''
from nscldaq.readoutgui.ReadoutGuiView import mainWindow
from nscldaq.readoutgui.RunTimerView import RunTimerView
from nscldaq.readoutgui.StateMachine import ReadoutStateMachine


class TimedRunController:
    '''
        See the file level docstring for a description of this class.
    '''
    def __init__(self):
        '''
        Set up the run transition signals.  We use its enter so we can distinguish
        between Begin and Resume.
        '''
        self._sm = ReadoutStateMachine.instance()
        
        # Once the first run starts this will be the run timer
        # view instance.
        
        self._view : None | RunTimerView = None
        
        self._sm.enter.connect(self._enter)    # 
    
    # Internal slots:
        
    def _enter(self, fromState : str, toState: str):
        
        # IF necessary, get the gui view
        
        if self._view is None:
            # Need the view and to establish the end signal connection
            self._view = mainWindow().centralWidget().RunTimer()
            self._view.end.connect(self._endTimedRun)
        
        match toState:
            case 'Active':
                # Start or resume:
                if fromState == 'Halted':
                    # Starting a run        
                    # Start the timer:
                    self._view.start()
                elif fromState == 'Paused':
                    self._view.resume()
            case 'Halted' | 'Paused':
                self._view.stop()
    
    def _endTimedRun(self):
        #  The run timer has expired on a timed run:
        
        # If it's legal, we push a transition to 'Halted'.
        if 'Halted' in self._sm.listTransitions():
            self._sm.transition('Halted')

