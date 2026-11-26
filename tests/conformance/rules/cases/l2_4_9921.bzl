//! case: l2_4_9921
//! doc: stdlib
//! section: 2.4
//! title: the removed long spelling GetEnvironmentVariable is not a member of Environment
//! rule: public static method Get(name: string): string?;
//! cites: 2.4
//! expect: reject
//! diagnostic: getenvironmentvariable
//! issue: 9385
module Conf;

public class Program
  public static method Main()
    Environment.GetEnvironmentVariable("A");
  end Main;
end Program;
