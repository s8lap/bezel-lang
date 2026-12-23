//! case: s30_14_9988
//! doc: spec
//! section: 30.14
//! title: a class field fifty records deep makes the outer record non-sendable
//! rule: a record is sendable iff it is not borrow-bearing and every field's type
//!   is sendable
//! cites: 30.14, 9.7
//! expect: reject
//! diagnostic: does not satisfy the constraint `where T: sendable`
//! notes: Trace: R0 holds Klass, so R0 and each wrapper is borrow-bearing.
module Conf;
import System;
import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;
public class S<T> where T: sendable
  public static method Ok(): int => 7;
end S;
public class Klass
  public property N: int := 0;
end Klass;
public record R0(A: Klass);
public record R1(A: R0);
public record R2(A: R1);
public record R3(A: R2);
public record R4(A: R3);
public record R5(A: R4);
public record R6(A: R5);
public record R7(A: R6);
public record R8(A: R7);
public record R9(A: R8);
public record R10(A: R9);
public record R11(A: R10);
public record R12(A: R11);
public record R13(A: R12);
public record R14(A: R13);
public record R15(A: R14);
public record R16(A: R15);
public record R17(A: R16);
public record R18(A: R17);
public record R19(A: R18);
public record R20(A: R19);
public record R21(A: R20);
public record R22(A: R21);
public record R23(A: R22);
public record R24(A: R23);
public record R25(A: R24);
public record R26(A: R25);
public record R27(A: R26);
public record R28(A: R27);
public record R29(A: R28);
public record R30(A: R29);
public record R31(A: R30);
public record R32(A: R31);
public record R33(A: R32);
public record R34(A: R33);
public record R35(A: R34);
public record R36(A: R35);
public record R37(A: R36);
public record R38(A: R37);
public record R39(A: R38);
public record R40(A: R39);
public record R41(A: R40);
public record R42(A: R41);
public record R43(A: R42);
public record R44(A: R43);
public record R45(A: R44);
public record R46(A: R45);
public record R47(A: R46);
public record R48(A: R47);
public record R49(A: R48);
public record R50(A: R49);
public record R51(A: R50);
public record R52(A: R51);
public record R53(A: R52);
public record R54(A: R53);
public record R55(A: R54);
public record R56(A: R55);
public record R57(A: R56);
public record R58(A: R57);
public record R59(A: R58);
public record R60(A: R59);
public record R61(A: R60);
public record R62(A: R61);
public record R63(A: R62);
public record R64(A: R63);
public record R65(A: R64);
public record R66(A: R65);
public record R67(A: R66);
public record R68(A: R67);
public record R69(A: R68);
public record R70(A: R69);
public class Program
  public static method Main(): int
    Console.WriteLine(S<R70>.Ok());
    return 0;
  end Main;
end Program;
