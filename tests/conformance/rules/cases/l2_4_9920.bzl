//! case: l2_4_9920
//! doc: stdlib
//! section: 2.4
//! title: a call to a member the Environment declaration does not list is rejected
//! rule: public static class Environment
//! cites: 2.4
//! expect: reject
//! diagnostic: nosuchthing
//! issue: 9385
module Conf;

public class Program
  public static method Main()
    Environment.NoSuchThing("A");
  end Main;
end Program;
