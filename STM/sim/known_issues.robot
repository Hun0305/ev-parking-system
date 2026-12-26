*** Settings ***
Documentation     가상 보드에서 찾았지만 아직 고치지 않은 문제. 고치면 통과해야 한다.
Suite Setup       Setup
Suite Teardown    Teardown
Test Setup        Boot Node
Test Teardown     Test Teardown
Resource          common.resource

*** Test Cases ***
Console Receiver Survives Printf
    # printf 의 HAL 잠금 구간에 수신 인터럽트가 걸리면 재무장이 거절된다.
    FOR    ${i}    IN RANGE    60
        Console Send    ALERT:${H1}:LED:ON:${i}|ALERT:${H2}:LED:ON:${i}|ALERT:${H1}:LED:OFF:${i}
        Run For    0.0333
    END
    Run For    6
    LED Should Be    plateLed1    False
    Console Send    ALERT:${H1}:LED:ON:777
    Run For    0.2
    LED Should Be    plateLed1    True

Broken LoRa Length Does Not Block Next Command
    # 길이 칸이 200 으로 깨진 머리말 뒤에 정상 명령이 온다.
    Execute Command    ${E22} ReceiveFromAir "AA5502020000000100C8"
    Run For    1
    Air Send    ALERT:${H1}:LED:ON:1
    Run For    1
    LED Should Be    plateLed1    True

LoRa Command Right After Boot
    # STM2 는 하트비트를 어긋내려고 5초 쉬는 동안 LoRa 명령도 처리하지 않는다.
    Air Send    ALERT:${H1}:LED:ON:1
    Run For    0.3
    LED Should Be    plateLed1    True
