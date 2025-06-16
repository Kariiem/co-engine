macro for reg*, start, end, step {
    local .again
    mov reg, start
.again:
define __loop_again .again
define __reg    reg
define __step   step
define __start  start
define __end    end

}

macro endfor {
    add __reg, __step
    cmp __reg, __end
if __step > 0
    jl __loop_again
else if __step < 0
    jg __loop_again
else
    err 'Step cannot be zero'
end if

restore __loop_again
restore __reg
restore __step
restore __start
restore __end
}
