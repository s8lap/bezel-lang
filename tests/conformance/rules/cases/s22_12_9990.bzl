//! case: s22_12_9990
//! doc: spec
//! section: 22.12
//! title: subclasses of one instantiation of a generic base share its static counter
//! rule: Each distinct instantiation has its own static state
//! cites: 22.12, 14.1
//! expect: run
//! output: 2 1 3
//! issue: 3524
//! notes: Trace: C1 and H share B<string> (count 2, seq 1 and 2); C2 counts in B<long>. Base fails with "Call parameter type does not match function signature" in the LLVM verifier.
module Conf;

public class B<T>
  private static _c: int := 0;
  public it: T; public seq: int;
  public constructor(v: T) it := v; _c := _c + 1; seq := _c; end constructor;
  public static method Count(): int => _c;
end B;
public class C1(v: string): B<string>(v) end C1;
public class C2(v: long): B<long>(v) end C2;
public class H: B<string>
  public constructor(v: string) base(v); end constructor;
end H;
public class Program
  public static method Main(): int
    using var a := new C1("a"); using var b := new H("b"); using var c := new C2(1L);
    Console.WriteLine($"{B<string>.Count()} {B<long>.Count()} {a.seq + b.seq}");
    return 0;
  end Main;
end Program;
