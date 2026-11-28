//! case: s2_3_9711
//! doc: spec
//! section: 2.3
//! title: a user class named DateTime shadows the built-in and its static Year is read through the type
//!   name
//! rule: every other always-available name may be shadowed by local declarations under the normal
//!   name-resolution rules
//! cites: 2.3, 2.7
//! expect: run
//! stdout: 7
//! notes: Harvested from the #9541 review (r43-rev-c238-9541, probe u01). DateTime is not in the
//!   non-shadowable first row of the always-available table, so the current-module class wins; its
//!   Year is a STATIC property, so DateTime.Year is a legal static read and the #9541 built-in-head
//!   refusal must not reach a user type.
module Conf;

public class DateTime
  public static property Year: int => 7;
end DateTime;

public class Program
  public static method Main()
    Console.WriteLine(DateTime.Year);
  end Main;
end Program;
