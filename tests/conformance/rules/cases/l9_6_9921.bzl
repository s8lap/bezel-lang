//! case: l9_6_9921
//! doc: stdlib
//! section: 9.6
//! title: assigning String.Length through an alias of a nullable string local is rejected
//! rule: public pure readonly property Length: int;
//! cites: 9.6, 23.1
//! expect: reject
//! diagnostic: read-only
//! issue: 9272
module Conf;

public class Program
  public static method Main()
    var t: string? := "x";
    var u := t;
    if u <> null then
      u.Length := 1;
    end;
  end Main;
end Program;
