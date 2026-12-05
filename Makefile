.PHONY: all clean flash flash-mgmt flash-ui flash-net run-ctl configure FORCE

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
	$(CTL_BIN) mgmt flash $(MGMT_BIN)

flash-ui: $(CTL_BIN) $(UI_BIN)
	$(CTL_BIN) ui flash $(UI_BIN)

flash-net: $(CTL_BIN) $(NET_ELF)
	$(CTL_BIN) net flash --partition-table $(NET_PARTITION) $(NET_ELF)

run-ctl: $(CTL_BIN)
	$(CTL_BIN) $(CTL_ARGS)

clean:
	cd link/ctl && cargo clean
	cd link/mgmt && cargo clean
	$(MAKE) -C firmware/ui clean
	$(MAKE) -C firmware/net clean

# Note- this is simple configure that is not meant to replace fl-identity
# Optional: make configure WIFI_SSID='My Network' WIFI_PASSWORD='My Password'
WIFI_SSID ?=
WIFI_PASSWORD ?=

# Quote for both the shell and the shell-style parser used by --execute.
configure_quote = '$(subst ','"'"',$(1))'
configure_wifi = $(if $(strip $(WIFI_SSID)),--execute $(call configure_quote,net wifi add $(call configure_quote,$(WIFI_SSID)) $(call configure_quote,$(WIFI_PASSWORD))))

configure: $(CTL_BIN)
	@echo "Configuring hactar"
	@$(CTL_BIN) --drain=true \
		--execute 'mgmt version set 17' \
		--execute 'wait 3' \
		--execute 'ui sframe-key set 7369787465656E2062797465206B6579' \
		--execute 'wait 1' \
		--execute "net channel set '{\"audio\": [\"cisco.com\",\"ff68267e-62cf-42c9-83ad-cadbae78fb02\",\"5e83aaee-8c43-462e-ada5-afbb63074fb9\",\"ptt\"], \"chat\": [\"cisco.com\",\"ff68267e-62cf-42c9-83ad-cadbae78fb02\",\"5e83aaee-8c43-462e-ada5-afbb63074fb9\",\"chat\"]}'" \
		--execute 'wait 1' \
		--execute "net ai set '{\"audio\":[\"cisco.com\",\"q_ai\",\"9d1a943f-0979-4190-82dc-494a4e0a1d92\",\"responses\"],\"cmd\":[\"cisco.com\",\"q_ai\",\"9d1a943f-0979-4190-82dc-494a4e0a1d92\",\"response_command\"],\"query\":[\"cisco.com\",\"q_ai\",\"9d1a943f-0979-4190-82dc-494a4e0a1d92\",\"questions\"]}'" \
		--execute 'wait 1' \
		--execute 'net relay-url set moq://frontline.m10x.org:33435' \
		--execute 'wait 1' \
		--execute 'net language set en-US' \
		--execute 'wait 1' \
		--execute 'net wifi add "m10x-interference" "goodlife"' \
		--execute 'wait 1' \
		$(configure_wifi)
	@echo "DONE!"

set_version_17: $(CTL_BIN)
	@echo "Setting hactar to version 17"
	$(CTL_BIN) --drain=true mgmt version set 17

full_configure: $(CTL_BIN) flash-mgmt set_version_17 flash-ui flash-net configure


%:
	@:
