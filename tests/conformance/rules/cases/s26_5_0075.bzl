//! case: s26_5_0075
//! doc: spec
//! section: 26.5
//! title: an instance field read through the type name is rejected
//! rule: the chain resolves against the type's nested types, enum constants and static members, declared or inherited
//! cites: 26.5, 2.7, 22.12
//! expect: reject
//! diagnostic: type name
//! notes: Harvested from the #9915 review (rev-m05m08, probe r01_instance_field_through_type). `Box.field`
//!   has a type as its chain head (2.7 rule 1), and `field` is an instance field: not a nested type, an
//!   enum constant or a static member, so the read names no member. The twin that reads the field through
//!   a value is s26_5_0078. The class and field are otherwise legal.
module Conf;

public class Box
  public field: int;
end Box;

public class Program
  public static method Main()
    Console.WriteLine(Box.field);
  end Main;
end Program;
