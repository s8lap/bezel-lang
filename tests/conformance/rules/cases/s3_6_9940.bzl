//! case: s3_6_9940
//! doc: spec
//! section: 3.6
//! title: a virtual generic method needing an int at its own type parameter is refused at the declaring body
//! rule: a use of its own parameter that its constraint set does not establish is a compile error at the declaring body
//! cites: 3.6, 5.1
//! expect: reject
//! diagnostic: type parameter
//! issue: 10110
//! notes: Harvested from the rev-m68 (#10110) review (probe s3_6_rev_m68_virtual_literal_reject; ruling control: #10110 closed, the fix rejected). The never-called non-virtual twin is NOT harvested: 3.6 rule 2 reads a use of a generic METHOD's own parameter at each instantiation, so a never-instantiated non-dispatched body is not decided by a spec sentence.
module Conf;
// trace: Make is a virtual method declaring type parameter T of its own: a dispatched generic method (3.6 rule 2). It has no instantiation site for the bodies dispatch reaches, so a use of T the constraints do not establish is an error at the declaring body. The elements 1, 2, 3 are int constants at element type T; 5.1 has no conversion from int to an unconstrained T. Refused at the declaration.
public class B
  public virtual method Make<T>(): owned Array<T> => [1, 2, 3];
end B;
