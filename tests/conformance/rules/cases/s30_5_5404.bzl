//! case: s30_5_5404
//! doc: spec
//! section: 30.5
//! title: a string returned through Task<Object> narrowed with `as string` is read after disposal
//! rule: a runtime-managed operand returned there — a box, a `string` — is kind 1 below
//!   with nothing for the teardown to dispose
//! cites: 28.9
//! expect: run
//! output: 1000
//! issue: 10252
//! notes: The task returns the string "hello", a runtime-managed operand (§28.9) with
//!   nothing for the teardown to dispose (§30.5). Each iteration reads `g!.Length` = 5,
//!   so n = 200 * 5 = 1000.
module M;
import System;
public class Program
  static async method A(): Task<Object>
    return "hello";
  end A;
  public static async method Main(): Task<int>
    var n := 0;
    for var i in 0 ..< 200 do
      do
        using var tk := Program.A();
        var o := await tk;
        var g := o as string;
        n := n + g!.Length;
      end;
    end for;
    Console.WriteLine(n);
    return 0;
  end Main;
end Program;
