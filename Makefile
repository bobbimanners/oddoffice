all: oddtext oddsheet
oddtext:
	$(MAKE) -C oddtext
oddsheet:
	$(MAKE) -C oddsheet
test: oddtext oddsheet
	$(MAKE) -C oddtext test
	$(MAKE) -C oddsheet test
install: oddtext oddsheet
	$(MAKE) -C oddtext install
	$(MAKE) -C oddsheet install
clean:
	$(MAKE) -C oddtext clean
	$(MAKE) -C oddsheet clean
.PHONY: all oddtext oddsheet test install clean
