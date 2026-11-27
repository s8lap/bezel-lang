//! case: s35_5_9901
//! doc: spec
//! section: 35.5
//! title: a string payload of a generic choice read by a case arm is a shared reference
//! rule: For a value-like choice, payload bindings are copies (value payloads) or shared references (`string`/runtime-managed payloads)
//! cites: 35.5, 35.11, 28.9
//! expect: run
//! stdout: 200
//! notes: Harvested from the #9588 review (r43-rev-m240-9588, q04_generic_ro). `Opt<string>` is a value-like
//!   choice (its payload is a runtime-managed string), so the arm `Some(v)` binds a shared reference and
//!   `Peek` returns 1 for the `Some` case. 200 iterations: 200.
module Conf;

public choice Opt<T> Some(v: T), Nothing();
  public static method Peek(a: Opt<T>): int => (case a of Some(v) => 1, Nothing() => 0);
end Opt;

public class Program
  public static method Main()
    var i := 0;
    var total := 0;
    while i < 200 do
      do
        var s := Opt<string>.Some("p" + (i + 1000).ToString());
        total := total + Opt<string>.Peek(s);
      end;
      i := i + 1;
    end;
    Console.WriteLine(total);
  end Main;
end Program;
