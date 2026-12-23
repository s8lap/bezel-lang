//! case: s32_12_0005
//! doc: spec
//! section: 32.12
//! title: a Ptr pointee may be a C-compatible record declared after the signature that names it
//! rule: `T` is drawn from the FFI-pointee set — integer types, `float`, `double`,
//!   `bool`, `IntPtr`, `UIntPtr`, and C-compatible records
//!   ([§32.13](#sec-c-compatible-records)).
//! cites: 32.13
//! expect: run
//! stdout: ok
//! notes: rv-minimax-B corpus-candidates/q02_forward_sig
module Conf;
import System;
import System.Interop;
public static class Mem
  public static method Peek(p: Ptr<TimeSpec>): int => 0;
end Mem;
public record TimeSpec(Sec: long, Nsec: long);

public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
