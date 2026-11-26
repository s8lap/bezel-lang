//! case: l10_1_9920
//! doc: stdlib
//! section: 10.1
//! title: assigning the read-only Length of a CString under a null test is rejected
//! rule: public readonly property Length: int;
//! cites: 10.1, 23.1
//! expect: reject
//! diagnostic: read-only
//! issue: 9272
module Conf;

public class Program
  public static method Main()
    var c: CString? := CString.From("hi");
    if c <> null then
      c.Length := 3;
    end;
  end Main;
end Program;
