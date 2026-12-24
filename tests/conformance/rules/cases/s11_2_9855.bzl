//! case: s11_2_9855
//! doc: spec
//! section: 11.2
//! title: override ToString also implements a ToString that a listed interface declares
//! rule: On a class, a member that implements an interface member is marked `override` only
//!   where it also overrides a virtual member of a base class.
//! cites: 11.2, 8.1, 14.2
//! expect: run
//! output: label
module Conf;

public interface IText
  method ToString(): string;
end IText;

public class Label: IText
  public override method ToString(): string => "label";
end Label;

public class Program
  public static method Main()
    using var l := new Label();
    var t: IText := l;
    Console.WriteLine(t.ToString());
  end Main;
end Program;
