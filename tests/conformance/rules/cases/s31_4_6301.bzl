//! case: s31_4_6301
//! doc: spec
//! section: 31.4
//! title: a non-nullable message chains into the built-in Exception constructor
//! rule: public pure constructor(message: string);
//! cites: 31.4, 12.8
//! expect: run
//! stdout: hello
//! notes: r49-m72-7233 corpus-candidates/s31_4_6825.bzl.
//!   The built-in `Exception` declares the message form, so the
//!   non-nullable `m` binds it and the message is carried; the first line
//!   is "hello".

module Conf;
public class MyEx: Exception
  public constructor(m: string) base(m); end constructor;
end MyEx;
public class Program
  public static method Main()
    var ex := new MyEx("hello");
    Console.WriteLine(ex.Message);
  end Main;
end Program;
