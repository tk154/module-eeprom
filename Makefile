CC 	   ?= gcc
LDLIBS := -lmnl

SRC_DIR := .
OUT_DIR := bin
OUT_BIN := $(OUT_DIR)/module_eeprom

MAIN_SRC := $(SRC_DIR)/main.c
SOURCES  := $(shell find -name "*.c" ! -wholename "$(MAIN_SRC)")

OBJECTS := $(patsubst %.c,$(OUT_DIR)/%.o,$(notdir $(SOURCES)))
vpath %.c $(dir $(SOURCES))

$(OUT_BIN): $(MAIN_SRC) $(OBJECTS)
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS) $(LDLIBS)

$(OUT_DIR)/%.o: $(SRC_DIR)/%.c | $(OUT_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(OUT_DIR):
	@mkdir -p $(OUT_DIR)

clean:
	@rm -rf $(OUT_DIR)
