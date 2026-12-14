; Standalone Windows x64 fixture. Its first 12 bytes and the load at
; offset 25 are fixed so the test is independent of compiler codegen.
OPTION CASEMAP:NONE
.code
PUBLIC frameFixtureCode
fixtureTick PROC FRAME
frameFixtureCode LABEL BYTE
    db 040h, 053h                       ; push rbx
    .pushreg rbx
    sub rsp, 080h
    .allocstack 080h
    .endprolog
    db 048h, 08Bh, 0D9h                ; mov rbx, rcx
    db 13 dup(090h)
    mov rcx, QWORD PTR [rbx+0AF888h]
    mov rax, QWORD PTR [rcx]
    call QWORD PTR [rax+048h]
    add rsp, 080h
    pop rbx
    ret
fixtureTick ENDP
END
