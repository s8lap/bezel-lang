//! case: s11_2_9691
//! doc: spec
//! section: 11.2
//! title: a class whose Name property is internal does not implement the interface property
//! rule: A member **matches** an interface member when it is declared `public`
//! cites: 11.2, 13.1
//! expect: reject
//! diagnostic: public
//! issue: 9794
//! notes: Harvested from the #9794 review (r43-rev-c229-9794; the class_internal shape of the producer's gtest
//!   suite sema_interface_property_public_witness_9794, written as a corpus program). `internal` is a
//!   visibility other than `public`, so the property is not a matching member, exactly as a private one
//!   is. Admitting twin: s11_2_9693.
module Conf;

public interface IName
  property Name: string;
end IName;

public class C: IName
  internal property Name: string := "x";
end C;

public class Program
  public static method Main()
    using var c := new C();
  end Main;
end Program;
