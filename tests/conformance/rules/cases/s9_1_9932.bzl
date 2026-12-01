//! case: s9_1_9932
//! doc: spec
//! section: 9.1
//! title: a positional record field may be named scoped, and a field after it parses normally
//! rule: PositionalField ::= Identifier ":" Type SerializedClause? EqualityClause?
//! cites: 9.1, A.3, B.2
//! expect: run
//! output: 3
//!   Point(X: 10, Y: 20)
//! issue: 9993
//! notes: Accepting twin of s9_1_9930 and s9_1_9931 (harvested from the #9993 and #10014 reviews,
//!   rev-m22 probe valid_positional_unchanged and rev-c22 probe accept_scoped_and_owned_names_A3).
//!   `scoped` is a contextual keyword with meaning only in specific syntactic positions (B.2), so as
//!   a positional field name it is an Identifier. Rendering of the second record is the positional
//!   form AUTHORING.md fixes.
module Conf;
// trace: R(1, 2): scoped is 1 and y is 2, so scoped + y is 3. Point renders positionally as
// trace: Point(X: 10, Y: 20)

public record R(scoped: int, y: int);
public record Point(X: int, Y: int);

public class Program
  public static method Main()
    var r := new R(1, 2);
    Console.WriteLine(r.scoped + r.y);
    var p := new Point(10, 20);
    Console.WriteLine(p);
  end Main;
end Program;
