APPS = oddtext oddsheet oddcal oddjob
all: $(APPS)
$(APPS):
	$(MAKE) -C $@
test: all
	$(MAKE) -C oddtext test
	$(MAKE) -C oddsheet test
	$(MAKE) -C oddcal test
	$(MAKE) -C oddjob test
	python3 tests/test_suite.py
	python3 tests/test_papercuts.py
	python3 tests/test_clipboard.py
	python3 tests/test_palette.py
	python3 tests/test_status.py
install: all
	$(MAKE) -C oddtext install
	$(MAKE) -C oddsheet install
	$(MAKE) -C oddcal install
	$(MAKE) -C oddjob install
clean:
	$(MAKE) -C oddtext clean
	$(MAKE) -C oddsheet clean
	$(MAKE) -C oddcal clean
	$(MAKE) -C oddjob clean
.PHONY: all $(APPS) test install clean
