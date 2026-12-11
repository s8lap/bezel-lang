//! case: s27_1_1_9704
//! doc: spec
//! section: 27.1.1
//! title: a () -> string value is usable as () -> string?
//! rule: a `() -> string` value as `() -> string?`
//! cites: 27.1.1
//! expect: run
//! stdout: hello
//! notes: Harvested from rev-m122 (cand_s27_1_1_return_string_to_nullable; #10594). Admitting twin of the
//!   reject rows: a string return slot relates by the nullable view.
module Conf;
// trace: A `string` return slot relates by the nullable view alone: `() -> string` is usable as `() -> string?`. h() calls Get and returns "hello", non-null, so the guarded WriteLine prints hello.
public class Program
  public static method Get(): string
    return "hello";
  end Get;
  public static method Main()
    var g: () -> string := Get;
    var h: () -> string? := g;
    var r := h();
    if r <> null then Console.WriteLine(r); end if;
  end Main;
end Program;
