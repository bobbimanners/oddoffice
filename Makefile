APPS = oddtext oddsheet oddcal oddjob oddperson
all: $(APPS)
$(APPS):
	$(MAKE) -C $@
test: all
	$(MAKE) -C oddtext test
	$(MAKE) -C oddsheet test
	$(MAKE) -C oddcal test
	$(MAKE) -C oddjob test
	$(MAKE) -C oddperson test
	python3 tests/test_suite.py
	python3 tests/test_papercuts.py
	python3 tests/test_clipboard.py
	python3 tests/test_table_exchange.py
	python3 tests/test_palette.py
	python3 tests/test_status.py
install: all
	$(MAKE) -C oddtext install
	$(MAKE) -C oddsheet install
	$(MAKE) -C oddcal install
	$(MAKE) -C oddjob install
	$(MAKE) -C oddperson install
clean:
	$(MAKE) -C oddtext clean
	$(MAKE) -C oddsheet clean
	$(MAKE) -C oddcal clean
	$(MAKE) -C oddjob clean
	$(MAKE) -C oddperson clean
.PHONY: all $(APPS) test install clean
