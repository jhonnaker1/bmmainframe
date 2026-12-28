//BMMFLIST JOB (1),TEST,CLASS=A,MSGCLASS=A,MSGLEVEL=(1,1),USER=HERC01,
// PASSWORD=CUL8TR
//* A program that gives Hercules a command, and prints its answer.
//ASM      EXEC PGM=IFOX00,PARM='DECK,NOOBJECT'
//SYSLIB   DD DSN=SYS1.MACLIB,DISP=SHR
//         DD DSN=SYS1.AMODGEN,DISP=SHR
//SYSUT1   DD UNIT=SYSDA,SPACE=(CYL,(1,1))
//SYSUT2   DD UNIT=SYSDA,SPACE=(CYL,(1,1))
//SYSUT3   DD UNIT=SYSDA,SPACE=(CYL,(1,1))
//SYSPUNCH DD DSN=&&OBJ,UNIT=SYSDA,SPACE=(TRK,(5,5)),DISP=(,PASS),
//            DCB=(RECFM=FB,LRECL=80,BLKSIZE=800)
//SYSPRINT DD SYSOUT=*
//SYSIN    DD *
         PRINT NOGEN
BMMFDEVL CSECT
         SAVE  (14,12)
         LR    12,15
         USING BMMFDEVL,12
         LA    2,SAVEAREA
         ST    13,4(2)
         ST    2,8(13)
         LR    13,2
         L     3,0(1)             THE PARM
         OPEN  (PRINT,(OUTPUT))
         GETMAIN RU,LV=4096,BNDRY=PAGE
         LR    8,1                A PAGE: THE ANSWER, THEN THE COMMAND
         LH    6,0(3)
         LR    2,6
         BCTR  2,0
         EX    2,COPY
         MODESET KEY=ZERO,MODE=SUP
         LRA   4,3968(8)
         LRA   5,0(8)
         O     6,WANTED
         LA    7,3968
         DC    X'83460008'        COMMAND 4 6, ANSWER 5 7
         LR    9,7
         MODESET KEY=NZERO,MODE=PROB
         LA    9,0(8,9)           ITS END
LINE     CR    8,9
         BNL   DONE
         MVI   TEXT,C' '
         MVC   TEXT+1(132),TEXT
         LA    5,TEXT+1
CHAR     CR    8,9
         BNL   PRINTIT
         CLI   0(8),X'15'
         BE    PRINTIT
         MVC   0(1,5),0(8)
         LA    5,1(5)
         LA    8,1(8)
         B     CHAR
PRINTIT  PUT   PRINT,TEXT
         LA    8,1(8)
         B     LINE
DONE     CLOSE (PRINT)
         L     13,4(13)
         RETURN (14,12),RC=0
COPY     MVC   3968(0,8),2(3)
WANTED   DC    0F'0',X'40000000'
SAVEAREA DS    18F
TEXT     DS    CL133
PRINT    DCB   DDNAME=PRINT,DSORG=PS,MACRF=PM,RECFM=FBA,LRECL=133,     X
               BLKSIZE=133
         END
//LINK     EXEC PGM=IEWL,PARM='AC=1',COND=(4,LT)
//SYSLMOD  DD DSN=SYS1.LINKLIB(BMMFDEVL),DISP=SHR
//SYSUT1   DD UNIT=SYSDA,SPACE=(CYL,(1,1))
//SYSPRINT DD SYSOUT=*
//SYSLIN   DD DSN=&&OBJ,DISP=(OLD,DELETE)
//DEVL     EXEC PGM=BMMFDEVL,PARM='DEVLIST',COND=(4,LT)
//STEPLIB  DD DSN=SYS1.LINKLIB,DISP=SHR
//PRINT    DD SYSOUT=*
//DEVL2    EXEC PGM=BMMFDEVL,PARM='DEVLIST RDR',COND=(4,LT)
//STEPLIB  DD DSN=SYS1.LINKLIB,DISP=SHR
//PRINT    DD SYSOUT=*
