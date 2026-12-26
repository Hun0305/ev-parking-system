# PC 에서 도는 펌웨어 단위 테스트. 보드도 ARM 툴체인도 필요 없다.
#   make test     명령 처리는 STM1, STM2 두 설정으로, LoRa 수신은 한 번 돌린다
CC     ?= gcc
CORE   := ../STM/Core
CFLAGS += -std=gnu11 -g -Wall -Wextra -fsanitize=address,undefined \
          -Istubs -I$(CORE)/Inc
DEPS   := $(wildcard stubs/*.h) $(wildcard $(CORE)/Inc/*.h) Makefile
ALERT  := test_alert_command.c $(CORE)/Src/alert_command.c
FRAME  := test_lora_frame.c $(CORE)/Src/lora_frame.c

.PHONY: test clean
test: build/test_stm1 build/test_stm2 build/test_lora_frame
	./build/test_stm1
	./build/test_stm2
	./build/test_lora_frame

build/test_stm%: $(ALERT) $(DEPS)
	@mkdir -p build
	$(CC) $(CFLAGS) -DBOARD_SELECT=$* $(ALERT) -o $@

build/test_lora_frame: $(FRAME) $(DEPS)
	@mkdir -p build
	$(CC) $(CFLAGS) $(FRAME) -o $@

clean:
	rm -rf build
