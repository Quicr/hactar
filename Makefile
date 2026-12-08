.PHONY: all clean flash flash-mgmt flash-ui flash-net run-ctl configure set_version_17 full_configure FORCE

# Simple configuration helper; not intended to replace fl-identity.
# Optional: make configure wifi_ssid='My Network' wifi_password='My Password'
wifi_ssid ?=
wifi_password ?=
port ?=

# Pass --port only when explicitly set
ctl_port = $(if $(strip $(port)),--port $(port))

# Quote for both the shell and the shell-style parser used by --execute.
configure_quote = '$(subst ','"'"',$(1))'
configure_wifi = $(if $(strip $(wifi_ssid)),--execute $(call configure_quote,net wifi add $(call configure_quote,$(wifi_ssid)) $(call configure_quote,$(wifi_password))))

CTL_BIN := link/ctl/target/release/ctl
MGMT_BIN := link/mgmt/target/thumbv6m-none-eabi/release/mgmt.bin
UI_BIN := firmware/ui/build/ui.bin
NET_ELF := firmware/net/build/net.elf
NET_PARTITION := firmware/net/build/partition_table/partition-table.bin

# Source file dependencies for Rust crates
CTL_SRCS := $(shell find link/ctl/src -name '*.rs') link/ctl/Cargo.toml
MGMT_SRCS := $(shell find link/mgmt/src -name '*.rs') link/mgmt/Cargo.toml
LINK_SRCS := $(shell find link/link/src -name '*.rs') link/link/Cargo.toml

.PHONY: all flash flash-mgmt flash-ui flash-net run-ctl

CTL_ARGS := $(filter-out run-ctl,$(MAKECMDGOALS))

all: $(CTL_BIN) $(MGMT_BIN) $(UI_BIN) $(NET_ELF)

$(CTL_BIN): $(CTL_SRCS) $(LINK_SRCS)
	cd link/ctl && cargo build --release

$(MGMT_BIN): $(MGMT_SRCS) $(LINK_SRCS)
	cd link/mgmt && cargo objcopy --release -- -O binary target/thumbv6m-none-eabi/release/mgmt.bin

$(UI_BIN): FORCE
	$(MAKE) -C firmware/ui compile

FORCE:

$(NET_ELF): FORCE
	$(MAKE) -C firmware/net compile

flash: flash-mgmt flash-ui flash-net

flash-mgmt: $(CTL_BIN) $(MGMT_BIN)
	$(CTL_BIN) $(ctl_port) mgmt flash $(MGMT_BIN)

flash-ui: $(CTL_BIN) $(UI_BIN)
	$(CTL_BIN) $(ctl_port) ui flash $(UI_BIN)

flash-net: $(CTL_BIN) $(NET_ELF)
	$(CTL_BIN) $(ctl_port) net flash --partition-table $(NET_PARTITION) $(NET_ELF)

run-ctl: $(CTL_BIN)
	$(CTL_BIN) $(CTL_ARGS)

clean:
	cd link/ctl && cargo clean
	cd link/mgmt && cargo clean
	$(MAKE) -C firmware/ui clean
	$(MAKE) -C firmware/net clean


configure: $(CTL_BIN)
	@echo "Configuring hactar"
	@$(CTL_BIN) $(ctl_port) --drain=true \
		--execute 'mgmt version set 17' \
		--execute 'wait 3' \
		--execute 'ui sframe-key set 7369787465656E2062797465206B6579' \
		--execute "net channel set '{\"audio\": [\"cisco.com\",\"ff68267e-62cf-42c9-83ad-cadbae78fb02\",\"5e83aaee-8c43-462e-ada5-afbb63074fb9\",\"ptt\"], \"chat\": [\"cisco.com\",\"ff68267e-62cf-42c9-83ad-cadbae78fb02\",\"5e83aaee-8c43-462e-ada5-afbb63074fb9\",\"chat\"]}'" \
		--execute "net ai set '{\"audio\":[\"cisco.com\",\"q_ai\",\"9d1a943f-0979-4190-82dc-494a4e0a1d92\",\"responses\"],\"cmd\":[\"cisco.com\",\"q_ai\",\"9d1a943f-0979-4190-82dc-494a4e0a1d92\",\"response_command\"],\"query\":[\"cisco.com\",\"q_ai\",\"9d1a943f-0979-4190-82dc-494a4e0a1d92\",\"questions\"]}'" \
		--execute 'net relay-url set moq://frontline.m10x.org:33435' \
		--execute 'net language set en-US' \
		$(configure_wifi)

set_version_17: $(CTL_BIN)
	@echo "Setting hactar to version 17"
	$(CTL_BIN) $(ctl_port) --drain=true mgmt version set 17

full_configure: $(CTL_BIN)
	$(MAKE) flash-mgmt
	$(MAKE) set_version_17
	$(MAKE) flash-ui
	$(MAKE) flash-net
	$(MAKE) configure

%:
	@:
