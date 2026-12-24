//! case: l6_4_0004
//! doc: stdlib
//! section: 6.4
//! title: the Atomic<T> element diagnostic names the type argument
//! rule: As in §4.19, `T` in the message stands for the type argument.
//! cites: 6.4
//! expect: reject
//! diagnostic: double is not eligible
//! issue: 10922
module Conf;

import System.Threading;

public class Program
  public static method Main()
    var a := new Atomic<double>(1.5);
  end Main;
end Program;
