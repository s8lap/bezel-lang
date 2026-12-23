//! case: s32_13_0006
//! doc: spec
//! section: 32.13
//! title: a C-compatible record may nest a record declared after it
//! rule: or another C-compatible record
//! cites: 32.12
//! expect: run
//! stdout: ok
//! notes: rv-minimax-B corpus-candidates/q43_field_order_in_class
module Conf;
import System;
import System.Interop;
public class H
  public Q: Ptr<Late>? := null;
  public method M(): int
    var p: Ptr<Late>? := null;
    return 1;
  end M;
end H;
public record Late(A: Later, B: [4]int);
public record Later(X: int, Y: Ptr<byte>);

public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
