//! case: s32_12_0006
//! doc: spec
//! section: 32.12
//! title: a nullable Ptr field may name a C-compatible record declared after the class
//! rule: `T` is drawn from the FFI-pointee set — integer types, `float`, `double`,
//!   `bool`, `IntPtr`, `UIntPtr`, and C-compatible records
//!   ([§32.13](#sec-c-compatible-records)).
//! cites: 32.13
//! expect: run
//! stdout: ok
//! notes: rv-minimax-B corpus-candidates/q03_forward_field
module Conf;
import System;
import System.Interop;
public class H
  public P: Ptr<TimeSpec>?;
end H;
public record TimeSpec(Sec: long, Nsec: long);

public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
