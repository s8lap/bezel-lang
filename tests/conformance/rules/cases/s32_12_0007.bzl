//! case: s32_12_0007
//! doc: spec
//! section: 32.12
//! title: a null Ptr local of a record declared after the class compares equal to null
//! rule: `T` is drawn from the FFI-pointee set — integer types, `float`, `double`,
//!   `bool`, `IntPtr`, `UIntPtr`, and C-compatible records
//!   ([§32.13](#sec-c-compatible-records)).
//! cites: 32.13
//! expect: run
//! stdout: True
//! notes: rv-minimax-B corpus-candidates/q33_local_fwd
module Conf;
import System;
import System.Interop;

public class Program
  public static method Main(): int
    var p: Ptr<TimeSpec>? := null;
    Console.WriteLine(p = null);
    return 0;
  end Main;
end Program;
public record TimeSpec(Sec: long, Nsec: long);
