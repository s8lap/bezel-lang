module L;
public class Node<T>
  public pre: int := 7;
  public value: T;
  public owned next: Node<T>?;
  public prev: Node<T>?;
  public tag: T?;
  public post: int := 21;
  public constructor(v: T) value := v; end constructor;
end Node;
public class Tree<T>
  public pre: int := 7;
  public owned root: Node<T>?;
  public post: int := 21;
  public method Add(v: T)
    var n := new Node<T>(v);
    n.next := move root;
    root := n;
  end Add;
  public method Top(): T return root!.value; end Top;
end Tree;
