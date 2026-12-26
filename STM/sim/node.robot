*** Settings ***
Documentation     실제 펌웨어 ELF 를 가상 NUCLEO-F401RE 에서 돌리는 시험.
Suite Setup       Setup
Suite Teardown    Teardown
Test Setup        Boot Node
Test Teardown     Test Teardown
Resource          common.resource

*** Test Cases ***
Boot Configures LoRa Module
    ${r}=    Read Value    ${E22} Registers
    Should Match Regexp    ${r}    ^00 0[12] 00 E7 03 1E 53 00 00$

Two Console Commands Back To Back
    Console Send    ALERT:${H1}:LED:ON:1|ALERT:${H2}:LED:ON:2
    Run For    0.1
    LED Should Be    plateLed1    True
    LED Should Be    plateLed2    True

Two LoRa Commands Back To Back
    Air Send    ALERT:${H1}:LED:ON:1|ALERT:${H2}:LED:ON:2
    Run For    0.1
    LED Should Be    plateLed1    True
    LED Should Be    plateLed2    True

Console And LoRa At The Same Time
    Console Send    ALERT:${H1}:LED:ON:1
    Air Send    ALERT:${H2}:LED:ON:2
    Run For    0.1
    LED Should Be    plateLed1    True
    LED Should Be    plateLed2    True

Eight Commands Keep Order
    Console Send    ALERT:${H1}:LED:ON:1|ALERT:${H2}:LED:ON:2|ALERT:${H1}:LED:OFF:3|ALERT:${H2}:LED:OFF:4|ALERT:${H2}:LED:ON:5|ALERT:${H1}:LED:ON:6|ALERT:${H2}:LED:OFF:7|ALERT:${H1}:LED:OFF:8
    FOR    ${want}    IN    slot=1(PA0) ON    slot=2(PA1) ON    slot=1(PA0) OFF    slot=2(PA1) OFF    slot=2(PA1) ON    slot=1(PA0) ON    slot=2(PA1) OFF    slot=1(PA0) OFF
        ${line}=    Wait For Next Line On Uart    timeout=1
        Should Contain    ${line.Line}    ${want}
    END
    Run For    0.05
    LED Should Be    plateLed1    False
    LED Should Be    plateLed2    False

Failsafe Turns LED Off After Five Seconds
    Console Send    ALERT:${H1}:LED:ON:1
    Run For    4.9
    LED Should Be    plateLed1    True
    Run For    0.2
    LED Should Be    plateLed1    False

Repeated ON Restarts Failsafe
    Console Send    ALERT:${H1}:LED:ON:1
    Run For    3
    Console Send    ALERT:${H1}:LED:ON:2
    Run For    4.8
    LED Should Be    plateLed1    True
    Run For    0.4
    LED Should Be    plateLed1    False

Command For Other Node Is Ignored
    Console Send    ALERT:HALL09:LED:ON:1
    Run For    0.1
    LED Should Be    plateLed1    False
    LED Should Be    plateLed2    False

Magnet Sends One Occupied Frame
    ${before}=    Read Value    ${E22} SentPackets
    Execute Command    sysbus.gpioPortA.hall1 Press
    Run For    0.6
    ${last}=    Read Value    ${E22} LastPayload
    Should Contain    ${last}    :${H1}:OCCUPIED:
    ${after}=    Read Value    ${E22} SentPackets
    ${n}=    Evaluate    int('${after}', 0) - int('${before}', 0)
    Should Be Equal As Integers    ${n}    1

Chattering Magnet Is Debounced
    ${before}=    Read Value    ${E22} SentPackets
    FOR    ${i}    IN RANGE    10
        Execute Command    sysbus.gpioPortA.hall1 Press
        Run For    0.02
        Execute Command    sysbus.gpioPortA.hall1 Release
        Run For    0.02
    END
    Run For    1
    ${after}=    Read Value    ${E22} SentPackets
    Should Be Equal    ${after}    ${before}

Commands Survive While Sensor Is Transmitting
    # 두 칸이 동시에 바뀌어 송신이 몰리는 동안 명령이 양쪽 길로 들어온다.
    Execute Command    sysbus.gpioPortA.hall1 Press
    Execute Command    sysbus.gpioPortB.hall2 Press
    Run For    0.2
    FOR    ${i}    IN RANGE    20
        Console Send    ALERT:${H1}:LED:ON:${i}
        Air Send    ALERT:${H2}:LED:ON:${i}
        Run For    0.0137
        Console Send    ALERT:${H1}:LED:OFF:${i}
        Air Send    ALERT:${H2}:LED:OFF:${i}
        Run For    0.0137
    END
    Console Send    ALERT:${H1}:LED:ON:99
    Air Send    ALERT:${H2}:LED:ON:99
    Run For    0.3
    LED Should Be    plateLed1    True
    LED Should Be    plateLed2    True
    ${bad}=    Read Value    ${E22} BadPackets
    Should Be Equal As Integers    ${bad}    0

Flame Is Reported Three Times
    # 처음 1번 + 200ms 간격 재전송 2번. 5초 텔레메트리가 오기 전에 센다.
    Skip If    ${FLAME} == 0    이 보드에는 불꽃 센서가 없음
    Run For    5
    Execute Command    sysbus.adc1 Level 4090
    Wait For Line On Uart    :FLAME01:DETECTED:    timeout=5
    Run For    0.8
    ${n}=    Read Value    ${E22} CountSent ":FLAME01:DETECTED:"
    Should Be Equal As Integers    ${n}    3
