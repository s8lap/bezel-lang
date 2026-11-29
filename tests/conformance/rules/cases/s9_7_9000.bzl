//! case: s9_7_9000
//! doc: spec
//! section: 9.7
//! title: a record constructor that rebinds its string parameter to a literal keeps the
//!   literal
//! rule: Reference-typed fields in records are always borrows; the record does not own
//!   what they point to.
//! cites: 9.7, 28.9, 22.3
//! expect: run
//! stdout: 3
//! issue: 9821
module Conf;
// trace: the constructor body assigns s := "lit" then S := s, so S names the literal and the caller's
// trace: freshly built string is untouched; Length is 3 (the record field is a borrow of the string it
// trace: names, section 9.7)

public record RD
  public readonly property S: string;
  public constructor(s: string)
    s := "lit";
    S := s;
  end constructor;
end RD;
public class Sink
  public property KeepD: RD := new RD("");
end Sink;
public class Program
  public static readonly K: Sink := new Sink();
  public static method Main()
    var i := 0;
    while i < 200 do
      var t := "q" + i.ToString();
      K.KeepD := new RD(t);
      i := i + 1;
    end;
    Console.WriteLine(K.KeepD.S.Length);
  end Main;
end Program;
