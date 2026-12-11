# Mac build of the real tinyDeskOS UI for screen previews. `make` then `./build/preview <dir>`.
FW     := ../../firmware
LVGL   := $(FW)/managed_components/lvgl__lvgl
BUILD  := build
# `make PUBLIC=1` builds build/preview-public: the public code alone, without the owner folder.
ifdef PUBLIC
OWN    :=
CONF   := $(FW)/config/public
OUT    := preview-public
else
OWN    := $(wildcard ../../owner/assets/*.c)
CONF   := $(FW)/config
OUT    := preview
endif
ASSETS := $(filter-out $(addprefix $(FW)/main/assets/,$(notdir $(OWN))),$(wildcard $(FW)/main/assets/*.c)) $(OWN)
CFLAGS := -O1 -w -I$(CONF) -DLV_CONF_INCLUDE_SIMPLE -I. -Istubs -I$(LVGL) -I$(LVGL)/src -I$(FW)/main -I$(FW)/managed_components/espressif__cjson/cJSON
LV_SRC := $(shell find $(LVGL)/src -name '*.c')
LV_OBJ := $(patsubst $(LVGL)/src/%.c,$(BUILD)/lvgl/%.o,$(LV_SRC))
APP    := preview.c ideas.c $(wildcard $(FW)/main/ui*.c) $(FW)/main/data.c $(FW)/main/demo.c $(FW)/main/wx_api.c $(FW)/main/mkt_api.c $(FW)/main/cal_api.c $(FW)/main/pf_api.c $(FW)/main/hs_api.c $(FW)/main/tk_api.c $(FW)/managed_components/espressif__cjson/cJSON/cJSON.c $(ASSETS)

$(BUILD)/$(OUT): $(LV_OBJ) $(APP) $(wildcard $(FW)/main/*.h) lv_conf.h $(CONF)/owner_config.h
	$(CC) $(CFLAGS) -o $@ $(APP) $(LV_OBJ) -lm

$(BUILD)/lvgl/%.o: $(LVGL)/src/%.c lv_conf.h
	@mkdir -p $(dir $@)
	@$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -rf $(BUILD)
