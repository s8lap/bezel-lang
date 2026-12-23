//! case: s32_13_0005
//! doc: spec
//! section: 32.13
//! title: a Ptr field of a generic class admits a generic record that is C-compatible at this instantiation
//! rule: a record is C-compatible iff every field's type is an FFI-compatible scalar
//! cites: 32.12, 3.6
//! expect: run
//! stdout: ok
//! notes: rv-minimax-B corpus-candidates/q42_box_generic_pair
module Conf;
import System;
import System.Interop;
public record Pair<T>(A: T, B: T);
public class Box<T>
  public P: Ptr<T>? := null;
end Box;

public class Program
  public static method Main(): int
    using var b := new Box<Pair<int>>();
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
