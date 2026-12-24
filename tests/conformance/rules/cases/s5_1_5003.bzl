//! case: s5_1_5003
//! doc: spec
//! section: 5.1
//! title: a bool element is not implicitly convertible to an integer element type
//! rule: The following are never implicit: … Between integers and `bool`.
//! cites: 5.1, 15.4
//! expect: reject
//! diagnostic: never implicit
//! notes: r49-m37-10940 corpus-candidates/b18_array_bool_elem.bzl.
module Conf;
import System;
public class Program
  public static method Main(): int
    var a: Array<long> := [true];
    Console.WriteLine(a[0]);
    return 0;
  end Main;
end Program;
