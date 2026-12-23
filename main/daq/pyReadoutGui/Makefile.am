TESTABLE_MODULES=StateMachine.py DataSourceManager.py DataSourceRegistry.py\
	StateSaveRestore.py
MODULES=$(TESTABLE_MODULES) StateView.py RunTimerView.py RunParamsView.py \
	DataSource.py DelaySource.py OutputManager.py \
	ReadoutGuiView.py pySSHProcess.py \
	FRIBDAQDataSource.py VMUSBDataSource.py DDASDataSource.py \
	MVLCDataSource.py Log.py DataSourceViews.py \
	DataSourceMenuControllers.py RunConfig.py DataSourceConfig.py \
	DataSourceController.py \
	EventLog.py EventLogManager.py EventLogViews.py EventLogControllers.py \
	Slave.py SlaveController.py OutputServer.py \
	RemoteDataSource.py \
	EventBuilder.py EventBuilderConfigGui.py EventBuilderManager.py \
	EventBuilderController.py ReadoutCallouts.py TimedRunController.py


INTERACTIVE_TESTS=testRunStateController.py
MODULE_DIR=@prefix@/pythonLibs/nscldaq/readoutgui
install-exec-local:
	$(mkinstalldirs) $(MODULE_DIR)
	for f in $(MODULES); \
	do \
	  $(INSTALL_SCRIPT) @srcdir@/$$f $(MODULE_DIR); \
	done
	$(INSTALL_SCRIPT) @srcdir@/pyReadoutGui.py @bindir@/pyReadoutGui

TESTS_ENVIRONMENT=PYTHONPATH=@prefix@/pythonLibs
TESTS=$(TESTABLE_MODULES)

EXTRA_DIST=pyReadoutGui.py $(MODULES) $(INTERActive_TESTS) pyReadoutGui.xml
