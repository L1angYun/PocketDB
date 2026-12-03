create database school;
use school;
create table user (string id, string name, float math, float cs, float english);
info table user;

insert into user set id='210001', name='liming', math=90, cs=92.5, english=87;
insert into user set id='210002', name='wanghong', math=55, cs=78, english=66.5;
insert into user set id='210003', name='zhaolei', math=72, cs=58, english=91;

select * from user;
select id, name from user where math<60;
select id, name, math from user order by math desc;
select id, name from user where math>60 and cs>60;
select id, name from user where math<60 or cs<60;

update user set math=60 where id='210002';
select id, math from user where id='210002';

delete from user where id='210001';
delete from user where math<60;
select * from user;

drop table user;
drop database school;
exit;
