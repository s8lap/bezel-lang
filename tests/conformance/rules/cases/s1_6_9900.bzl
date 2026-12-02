//! case: s1_6_9900
//! doc: spec
//! section: 1.6
//! title: a record shorthand in an expression position does not swallow the next statement's missing semicolon
//! rule: Every statement terminates with a semicolon.
//! cites: 1.6, 21.10
//! expect: reject
//! diagnostic: ';'
//! issue: 10164
//! notes: Harvested from rev-m101 (bad_then_missing_semi). The first statement is itself rejected (record is not an expression, 21.10); the case pins that the genuine missing terminator on `var b := 5` is still reported after it.
module Conf;
// trace: `var b := 5` is followed by `var c := 6;` with no `;` after 5, which breaks the statement-termination rule; the earlier bad shorthand must not hide it.
public class Program
  public static method Main(): int
    var a := record R(x: int);
    var b := 5
    var c := 6;
    return 0;
  end Main;
end Program;
