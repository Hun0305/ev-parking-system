*** Settings ***
Resource          ${RENODEKEYWORDS}

*** Variables ***
${ELF}          ${CURDIR}/build/stm1/fw.elf
${H1}           HALL01
${H2}           HALL02
${FLAME}        1
${BOOT_WAIT}    0.1
${E22}          sysbus.gpioPortC.e22

*** Keywords ***
Boot Node
    Reset Emulation
    Execute Command    $elf=@${ELF}
    Execute Command    include @${CURDIR}/node.resc
    Create Terminal Tester    sysbus.usart2    timeout=8    defaultPauseEmulation=true
    Wait For Line On Uart    LORA CFG OK
    Wait For Line On Uart    FreeRTOS
    Run For    ${BOOT_WAIT}

Run For
    [Arguments]    ${seconds}
    Execute Command    emulation RunFor "${seconds}"

LED Should Be
    [Arguments]    ${led}    ${state}
    ${s}=    Execute Command    sysbus.gpioPortA.${led} State
    Should Contain    ${s}    ${state}    msg=${led} 상태가 ${state} 가 아님

Read Value
    [Arguments]    ${command}
    ${v}=    Execute Command    ${command}
    ${v}=    Strip String    ${v}
    RETURN    ${v}

Console Send
    [Arguments]    ${lines}
    Execute Command    sysbus.usart2 InjectLines "${lines}"

Air Send
    [Arguments]    ${lines}    ${seq}=1
    Execute Command    ${E22} ReceiveAlerts "${lines}" ${seq}
