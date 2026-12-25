# PC 에서 도는 펌웨어 단위 테스트. 보드도 ARM 툴체인도 필요 없다.
#   make test     STM1, STM2 두 보드 설정으로 모두 돌린다
CC     ?= gcc
CORE   := ../STM/Core
CFLAGS += -std=gnu11 -g -Wall -Wextra -fsanitize=address,undefined \
          -Istubs -I$(CORE)/Inc
SRCS   := test_alert_command.c $(CORE)/Src/alert_command.c
DEPS   := $(SRCS) $(wildcard stubs/*.h) $(CORE)/Inc/alert_command.h \
          $(CORE)/Inc/board_config.h Makefile

.PHONY: test clean
test: build/test_stm1 build/test_stm2
	./build/test_stm1
	./build/test_stm2

build/test_stm%: $(DEPS)
	@mkdir -p build
	$(CC) $(CFLAGS) -DBOARD_SELECT=$* $(SRCS) -o $@

clean:
	rm -rf build
