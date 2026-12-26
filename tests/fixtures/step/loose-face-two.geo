// Two boxes that touch at x = 10, and a face beside them that is in no solid.
SetFactory("OpenCASCADE");
Box(1) = {0,0,0,10,20,30};
Box(2) = {10,0,0,10,20,30};
Rectangle(100) = {40,0,0,5,5};
